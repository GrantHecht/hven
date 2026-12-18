import GlobalizationProofs.SqpDriverZeroTolWitness
import GlobalizationProofs.SqpDriverP5Inf

/-!
# The SQP driver transition model: the two-variable content witness, the run (pin 907091f84)

Status: **witness added 2026-12-18; REVIEWED 2026-12-18** (PROCESS rule 2; an independent review
at `d10467ea2`, no blocking finding; its riders are applied in this header, dated 2026-12-18;
riders text REVIEWED 2026-12-18).
This module builds the run and proves the facts the P5 theorems read;
`SqpDriverP5Witness2DApply` applies them. No statement is changed here. Code pin `907091f84`;
scope: both experimental radius keys off. Notes: `proofs/lean/notes/sqp-driver-p3p5-statements.md`
§3.12, §3.13. Model to follow: the 1-D witness
`SqpDriverZeroTolWitness`, whose `x`-iteration, multipliers and `pred_x` are reused verbatim
(`zX`, `zStep`, `zLam`, `zPred`).

**Why a second witness.** On the 1-D run the criticality measure is identically zero, so every P5
criticality hypothesis and conclusion holds vacuously there. Here the tangent space of the one row
is the `y`-axis, the criticality value is `χ = |∂f/∂y| = y + y³ > 0`, and `χ → 0`: the only witness
in which the L-rows' premise `ε ≤ χ` is met and the counts and the trichotomy have content.

**The problem.** Two variables `(x, y)`, ONE equality row, no inequality row, no bounds
(`d2Sig`: `n = 2`, `me = 1`, `mi = 0`):
`f(x, y) = x + y²/2 + y⁴/4`, `c(x, y) = x + x²`, `h = |c|` (EV-4), every evaluation at its own point
(`d2Eval`). Start `(1/4, 1)` (`f = 1`, `h = 5/16`), radius `Δ = 1`. The limit is `(0, 0)`:
`c'(0, 0) = (1, 0)` (LICQ), `λ* = -1` with `L = f + λc`, and `∇²L = diag(2λ*, 1)` is positive on
the tangent space `{d_x = 0}` (SOSC).

**The QP readings are the QP's own (exact arithmetic; ARGUED).** The QP of major `k` minimizes
`g·p + ½ pᵀHp` over `c + c'·p = 0`, `‖p‖∞ ≤ Δ`, with the exact Lagrangian Hessian at the multiplier
the state holds, `H = diag(2λ_k, 1 + 3y_k²)` (`‖H‖ ≤ 4`). The row fixes
`p_x = -(x + x²)/(1 + 2x)` (`zStep`); the `y`-part is separate, convex, and its minimizer over
`|p_y| ≤ Δ` is the clipped Newton step `max(-g/H, -Δ)`, `g = y + y³`, `H = 1 + 3y²` (`d2Qy`). At the
tried radius `Δ = 1` the step is unclipped (`|p_y| ≤ y ≤ 1`, `d2Qy_one`), strictly inside the
radius (`d2_step_inside`), so the answer is `optimal`, `regionLimited = false`. The recorded
`pred = -(g·p + ½ pᵀHp) = pred_x + m_y` (`d2Pred`; `pred_x = zPred`). The multiplier is the QP's
own (argued, below): its `x`-row gives the 1-D recursion `λ_{k+1} = -(1 + 2λ_k p_x)/(1 + 2x_k)` (`zLam`). Iterates:
`x_{k+1} = x_k²/(1 + 2x_k)` and `y_{k+1} = 2y_k³/(1 + 3y_k²)` (Newton, `add_d2Ys`):
`(1/4, 1) → (1/24, 1/2) → (1/624, 1/7) → (1/390624, 1/182) → …`, positive, halving at least
(`zX_succ_le`, `d2Y_succ_le`), pairwise distinct (`d2Y_strictAnti`), `→ (0, 0)`.

**Status of the QP answers (2026-12-18, review rider): ARGUED, not proved.** The Lean proves the
pieces (the row fixes `p_x`, the `y`-step and its bounds, the recorded `pred`, the multiplier
recursion), but the oracle relation `d2O.qp` is the weakest one the contract rows allow (it does
not say the answer solves the QP), and the multiplier `zLam` is a DEFINITION, not a proved KKT
row. An independent hand check with exact fractions confirmed the answers: at each major the step
is the unique KKT point of the QP, with the Hessian at the state's multiplier as the code builds
it, and the KKT residuals are exactly `0` at `k = 0..4`.

**The acceptances are f-type** (`d2_judge`): ceiling `h_{k+1} ≤ 5/16 ≤ τ = 100`; switching
`0.999·h_k² ≤ |p_x| ≤ pred` (as in 1-D, `m_y ≥ 0`); Armijo, since the actual `y`-decrease at the
Newton step dominates `m_y` (`d2Phi_newton`: `φ(y) - φ(y + q) = m_y(q) - q³(y + q/4) ≥ m_y(q)`). Every
major is `ACCEPT/F·COMMIT` (`d2_major`), `τ` stays `100`, the radius stays `1` (growth needs a
binding step), no rejects, no restores.

**The driver readings.** `kf = qf = true`, no B2, no elastic route, no stop, no limit flag, no
polish, SOC off. `converged = within = false`: the shipped test needs `h ≤ feasTol`
(S:10017-10018) and `h_k > 0` at every state (`z_h_pos`); at a positive `feasTol` this is checked
per state where it is used (`SqpDriverP5Witness2DApply`, `d2Sh_h`). `resid` (read by no branch: no
watch is armed) records `max(|1 + λ_k(1 + 2x_k)|, y_k + y_k³, h_k)`.

**The equality basis is recorded OFF (2026-12-18, review rider).** The run records `eqb = false`
in every state and `eqbB = false`, `eqbRung = none`, `eqbOn = false`, `eqbZ = false` in every
answer, and EQ-9 is read with `on = id` (`d2_eqb`). At the release the default is ON:
`equality_basis = true` (`include/hven/sqp/sqp_options.h:398`) and the solve start sets
`st.eqb.on = opts_.advanced.equality_basis && seam.me() > 0` (S:6302), so with `me = 1` the shipped
solve starts with the basis on. All four `EqbConform` clauses therefore hold vacuously here:
`rebuild` and `rung` through the recorded `false`/`none`, `view` and `handOff` through the zero
step not firing (and `eqbOn = false`). The effect on this run is nil: the one row is independent
(`c'(x, y) = (1 + 2x, 0) ≠ 0` on the run), so the basis drops nothing and every QP is the one the
basis-off solve builds (a split that drops nothing leaves every QP byte-identical to off,
`sqp_options.h:394`).

**The run is parametric in the tolerances** (`d2B ft ot qt`, `cmCfg` with the three tolerances
replaced; `d2BM … M` with the budget `M`). Its writes read only the zero-step test's
`qpFeasTol`: the invariant (`d2_inv_all`) and the majors (`d2_major`) hold up to every `N` before
which the zero-step test does not fire (`d2_notZero`: it does not fire while `qpFeasTol < |p_y|`).

**The trial map** `d2T o` (erased point `j` is state `s = o + j`): at radius `Δ` the QP's own
answer at that radius WHEREVER THE QP IS FEASIBLE (`|p_x| ≤ Δ`): trial `(x_{s+1}, y_s + max(-g/H, -Δ))`
with its evaluation, `pred = pred_x + m_y(max(-g/H, -Δ))`; criticality `y_s + y_s³`. At `Δ < |p_x|`
the QP is infeasible and the value is NOT a QP answer; no row reads it there (every row is gated by
`μc·h ≤ Δ`, `μc = 1`, and `|p_x| ≤ h`, `zStep_le_h`). At the one tried radius `Δ = 1` it is the
run's recorded answer (`d2_conformAt`).

**The rows, at EVERY state (no tail index, no ε-gate needed):**
* L3 (`c₁ = ½`, `κH = 4`, `μc = 1`, `ν = 1`), `d2_L3`, `d2_L3hi`: unclipped
  `m_y = g²/(2H) ≥ g²/10`; clipped `m_y = gΔ - ½HΔ² ≥ ½gΔ`; `pred_x ≥ |p_x| ≥ 0`.
* L7f (`n = 1`, `M = 9/4`), `d2_L7f`: `ared - pred = λ p_x² - q³(y + q/4)`, with `λ ∈ [-1, 0]`,
  `|p_x| ≤ Δ`, `q ≤ 0`, `|q| ≤ Δ ≤ 1`: `≥ -Δ² - Δ²/4 ≥ -(9/4)Δ²`.
* L7h (`½·n·m·M = 1`: `m = 8/9`), `d2_L7h`: `h(trial) = c(x + p_x) = p_x² ≤ Δ²` (`zStep_c`).
* Switching at every radius (`d2_switch_all`): `0.999·h² ≤ pred(Δ)`; so no h-type acceptance exists
  at any radius.

**Each stretch is one major** (`d2_iota_succ`): every major commits at radius `1` and the iterates
are pairwise distinct, so a map conforming at an erased point forces `ι (j + 1) = ι j + 1`. This
pins the erased indices the P5 theorems export only existentially.

**NOT exercised** (rule 5): a rejected rung (`JudgedFin` and `p5_reject` only vacuously, the
ladder only with `m = 0`; a rejected first trial is not available on this problem: see
`SqpDriverP5Witness2DApply`); the h-type arm (switching holds at every radius); a resume, a stay,
an undo, the restoration cap, the radius floor and growth; the warm keys, B2, SOC, slack reset,
failure steps. Added 2026-12-18 (review rider): inequality rows and bounds (`mi = 0`, no box, so
complementarity and the dual sign are never non-trivial); the equality basis ON, and the Z0
hand-off (the basis is recorded off, above); the watchdog; scaling.

MODEL statements. Tolerance gaps (PROCESS rule 7): ℝ width (FP-11), ℝ `h` (FP-9), exact ℝ
arithmetic (the readings are the QP's own in exact arithmetic only; in IEEE double the iterates
underflow after a few majors); `FunnelStrategy` only; production build only.
-/

namespace GlobalizationProofs

namespace SqpDriver

noncomputable section

open Classical Filter Topology SqpCriticality

section Witness2D

/-! ## 1. The signature, the points, the `y`-iteration -/
/-- Two primal variables, ONE equality row, no inequality rows, no bounds (`clamp = id`), every
opaque carrier `Unit` but the equality basis, `Bool` (as `cmSig`). -/
def d2Sig : Sig where
  n := 2
  me := 1
  mi := 0
  Bundle := Unit
  QpCtx := Unit
  Eqb := Bool
  Seed := Unit
  FP := Unit
  Best := Unit
  clamp := id

/-- The point `(a, b)` of `ℝ²`. -/
def d2Pt (a b : ℝ) : Vec d2Sig.n := ![a, b]

/-- The coordinates of a point of `ℝ²` (`d2Px`, `d2Py`). -/
def d2Px (v : Vec d2Sig.n) : ℝ := v ⟨0, by decide⟩
def d2Py (v : Vec d2Sig.n) : ℝ := v ⟨1, by decide⟩

@[simp] theorem d2Px_pt (a b : ℝ) : d2Px (d2Pt a b) = a := rfl
@[simp] theorem d2Py_pt (a b : ℝ) : d2Py (d2Pt a b) = b := rfl

@[simp] theorem d2Pt_add (a b c d : ℝ) : d2Pt a b + d2Pt c d = d2Pt (a + c) (b + d) := by
  funext i
  fin_cases i <;> rfl

theorem norm_d2Pt_le {a b r : ℝ} (hr : 0 ≤ r) (ha : |a| ≤ r) (hb : |b| ≤ r) : ‖d2Pt a b‖ ≤ r := by
  refine (pi_norm_le_iff_of_nonneg hr).mpr fun i => ?_
  fin_cases i
  · exact (Real.norm_eq_abs a).trans_le ha
  · exact (Real.norm_eq_abs b).trans_le hb

theorem abs_le_norm_d2Pt (a b : ℝ) : |b| ≤ ‖d2Pt a b‖ := by
  have h := norm_le_pi_norm (d2Pt a b) (⟨1, by decide⟩ : Fin 2)
  change ‖b‖ ≤ _ at h
  rwa [Real.norm_eq_abs] at h

/-- The `y`-part of the problem: `∂f/∂y = g(y) = y + y³` (the criticality value), the exact
`∂²f/∂y² = H(y) = 1 + 3y²`, the Newton step `-g/H`, the model decrease `m_y(q) = -(g q + ½ H q²)`,
the clipped step `max(-g/H, -Δ)` (the radius-`Δ` QP's `y`-answer), and `φ(y) = y²/2 + y⁴/4`. -/
def d2G (y : ℝ) : ℝ := y + y ^ 3
def d2H (y : ℝ) : ℝ := 1 + 3 * y ^ 2
def d2Ys (y : ℝ) : ℝ := -d2G y / d2H y
def d2My (y q : ℝ) : ℝ := -(d2G y * q + 1 / 2 * d2H y * q ^ 2)
def d2Qy (y Δ : ℝ) : ℝ := max (d2Ys y) (-Δ)
def d2Phi (y : ℝ) : ℝ := y ^ 2 / 2 + y ^ 4 / 4

/-- The `y`-iterates: `y₀ = 1`, `y_{k+1} = y_k + p_y = 2y_k³/(1 + 3y_k²)`. -/
def d2Y : ℕ → ℝ
  | 0 => 1
  | k + 1 => d2Y k + d2Ys (d2Y k)

theorem d2H_pos (y : ℝ) : 0 < d2H y := by unfold d2H; positivity

theorem d2Phi_add (y q : ℝ) : d2Phi y - d2Phi (y + q) = d2My y q - (y * q ^ 3 + q ^ 4 / 4) := by
  unfold d2Phi d2My d2G d2H; ring

theorem d2Ys_bd {y : ℝ} (hy : 0 < y) : -y ≤ d2Ys y ∧ d2Ys y < 0 := by
  have hH := d2H_pos y
  unfold d2Ys
  constructor
  · rw [le_div_iff₀ hH]; unfold d2G d2H; nlinarith [pow_pos hy 3]
  · rw [div_lt_iff₀ hH]; unfold d2G; nlinarith [pow_pos hy 3]

theorem add_d2Ys {y : ℝ} : y + d2Ys y = 2 * y ^ 3 / (1 + 3 * y ^ 2) := by
  have hH := d2H_pos y
  unfold d2Ys d2G d2H; unfold d2H at hH
  field_simp
  ring

theorem d2Y_bd : ∀ k, 0 < d2Y k ∧ d2Y k ≤ 1
  | 0 => by norm_num [d2Y]
  | k + 1 => by
    obtain ⟨h0, h1⟩ := d2Y_bd k
    show 0 < d2Y k + d2Ys (d2Y k) ∧ d2Y k + d2Ys (d2Y k) ≤ 1
    rw [add_d2Ys]
    have hd : 0 < 1 + 3 * d2Y k ^ 2 := by positivity
    refine ⟨by positivity, ?_⟩
    rw [div_le_iff₀ hd]
    nlinarith [pow_pos h0 2, pow_pos h0 3]

theorem d2Y_succ_le (k : ℕ) : d2Y (k + 1) ≤ d2Y k / 2 := by
  obtain ⟨h0, h1⟩ := d2Y_bd k
  show d2Y k + d2Ys (d2Y k) ≤ d2Y k / 2
  rw [add_d2Ys, div_le_iff₀ (by positivity)]
  nlinarith [pow_pos h0 2, pow_pos h0 3]

theorem d2Y_succ_lt (k : ℕ) : d2Y (k + 1) < d2Y k := by
  have := d2Y_succ_le k; have := (d2Y_bd k).1; linarith

theorem d2Y_strictAnti : StrictAnti d2Y := strictAnti_nat_of_succ_lt d2Y_succ_lt

theorem d2Y_le_geom : ∀ k : ℕ, d2Y k ≤ (1 / 2) ^ k
  | 0 => by norm_num [d2Y]
  | k + 1 => by
    have := d2Y_succ_le k; have := d2Y_le_geom k
    rw [pow_succ]; linarith

theorem d2Y_tendsto : Tendsto d2Y atTop (𝓝 0) :=
  tendsto_of_tendsto_of_tendsto_of_le_of_le tendsto_const_nhds
    (tendsto_pow_atTop_nhds_zero_of_lt_one (r := (1 / 2 : ℝ)) (by norm_num) (by norm_num))
    (fun k => (d2Y_bd k).1.le) d2Y_le_geom

theorem d2Qy_bd {y Δ : ℝ} (hy : 0 < y) (hΔ : 0 ≤ Δ) :
    d2Ys y ≤ d2Qy y Δ ∧ -Δ ≤ d2Qy y Δ ∧ d2Qy y Δ ≤ 0 := by
  have := (d2Ys_bd hy).2
  exact ⟨le_max_left _ _, le_max_right _ _, max_le this.le (by linarith)⟩

theorem d2Qy_one {y : ℝ} (hy : 0 < y) (hy1 : y ≤ 1) : d2Qy y 1 = d2Ys y := by
  have := (d2Ys_bd hy).1
  exact max_eq_left (by linarith)

/-- The model decrease of the clipped `y`-step is nonnegative. -/
theorem d2My_nonneg {y Δ : ℝ} (hy : 0 < y) (hΔ : 0 ≤ Δ) : 0 ≤ d2My y (d2Qy y Δ) := by
  obtain ⟨h1, -, h3⟩ := d2Qy_bd hy hΔ
  have hH := d2H_pos y
  have hs : -d2G y ≤ d2H y * d2Qy y Δ := by
    have : d2Ys y * d2H y = -d2G y := by unfold d2Ys; field_simp
    nlinarith
  unfold d2My
  nlinarith

/-- **The L3 bound on the `y`-part** (`c₁ = ½`, `κH = 4`): `½·g·min(g/5, Δ) ≤ m_y(q(Δ))`. -/
theorem d2My_cauchy {y Δ : ℝ} (hy : 0 < y) (hy1 : y ≤ 1) (hΔ : 0 < Δ) :
    1 / 2 * (d2G y * min (d2G y / (1 + 4)) Δ) ≤ d2My y (d2Qy y Δ) := by
  have hH := d2H_pos y
  have hg : 0 < d2G y := by unfold d2G; positivity
  have hH4 : d2H y ≤ 4 := by unfold d2H; nlinarith
  have hsH : d2Ys y * d2H y = -d2G y := by unfold d2Ys; field_simp
  rcases le_or_gt (-Δ) (d2Ys y) with hc | hc
  · -- unclipped: q = -g/H, m = g²/(2H) ≥ g²/10
    have hq : d2Qy y Δ = d2Ys y := max_eq_left hc
    rw [hq]
    have hm : d2My y (d2Ys y) = d2G y ^ 2 / (2 * d2H y) := by
      unfold d2My d2Ys; field_simp; ring
    rw [hm, le_div_iff₀ (by positivity)]
    have : min (d2G y / (1 + 4)) Δ ≤ d2G y / 5 := le_trans (min_le_left _ _) (by norm_num)
    nlinarith [mul_le_mul_of_nonneg_left this hg.le]
  · -- clipped: q = -Δ, Δ·H < g
    have hq : d2Qy y Δ = -Δ := max_eq_right hc.le
    rw [hq]
    have hΔH : Δ * d2H y < d2G y := by
      have : d2Ys y * d2H y < -Δ * d2H y := mul_lt_mul_of_pos_right hc hH
      linarith
    have : min (d2G y / (1 + 4)) Δ ≤ Δ := min_le_right _ _
    unfold d2My
    nlinarith [mul_le_mul_of_nonneg_left this hg.le]

/-! ## 2. Driver objects -/

/-- The evaluation: `f(x, y) = x + y²/2 + y⁴/4`, ONE row `c = x + x²`, `h = |c|` (EV-4), finite. -/
def d2Eval (v : Vec d2Sig.n) : Vals d2Sig :=
  ⟨rv (d2Px v + d2Phi (d2Py v)), rv |d2Px v + d2Px v ^ 2|, true, ()⟩

/-- The configuration: `cmCfg` (the shipped funnel constants `cmK`, `Δmin = 1/100`, `Δinit = 1`,
`Δmax = 10`, `ratio` growth) with `feasTol = ft`, `optTol = ot`, `qpFeasTol = qt`; `d2BM` with the
budget `maxIter = M`. -/
def d2B (ft ot qt : ℝ) : Cfg := { cmCfg with feasTol := ft, optTol := ot, qpFeasTol := qt }
def d2BM (ft ot qt : ℝ) (M : ℕ) : Cfg := { d2B ft ot qt with maxIter := M }

/-- The oracles: the weakest relations satisfying the contract rows QP-1, QP-14, QP-15, EL-4, EL-6,
SOC-4 and RS-22 (as `cmO`/`rfO`/`zO`), with `Ev` the evaluation of this problem. -/
def d2O : Oracles d2Sig where
  qp _ q := q.status ≠ .inexact ∧ (q.p = none → q.pred.fin = none) ∧
    (q.status = .optimal → q.p.isSome = true)
  lad _ _ r := (r.usable = true → r.proj.status = .optimal) ∧
    (r.weightExh = true → r.proj.status = .optimal) ∧ (r.proj.p = none → r.proj.pred.fin = none) ∧
    (r.usable = true → r.proj.p.isSome = true)
  soc _ a := a.status ≠ .inexact
  sub _ o := (∀ x, o.xr = some x → o.evr = d2Eval x ∧ o.hR = (d2Eval x).h) ∧ o.evr.h = o.hR ∧
    ∀ h, o.hR.fin = some h → 0 ≤ h
  ev _ x v := v = d2Eval x
  build _ _ _ := True
  eqb _ _ _ := True

/-- Major `k`'s QP step at the tried radius `Δ = 1`: `(p_x, p_y) = (zStep x_k, -g/H)`. -/
def d2Step (k : ℕ) : Vec d2Sig.n := d2Pt (zStep (zX k)) (d2Ys (d2Y k))

/-- Major `k`'s recorded `pred = -(g·p + ½ pᵀHp)` at the state's multiplier: `pred_x + m_y`. -/
def d2Pred (k : ℕ) : ℝ := zPred k + d2My (d2Y k) (d2Ys (d2Y k))

/-- A placeholder ladder projection (never read: no major routes to the elastic ladder). -/
def d2QsInf : QpOut d2Sig :=
  { status := .infeasible, p := none, regionLimited := false, walkOwns := false,
    fallback := false, certRefusals := false, depOrZero := false, cuts := false, pred := .nan,
    fp := (), seed := (), lamE := 0, lamI := 0 }

/-- Major `k`'s QP answer: optimal, the step `d2Step k`, NOT region-limited (`d2_step_inside`), the
QP's own `pred` and multiplier `λ_{k+1}`. -/
def d2Qs (k : ℕ) : QpOut d2Sig :=
  { status := .optimal, p := some (d2Step k), regionLimited := false, walkOwns := false,
    fallback := false, certRefusals := false, depOrZero := false, cuts := false,
    pred := rv (d2Pred k), fp := (), seed := (), lamE := fun _ => zLam (k + 1), lamI := 0 }

/-- The evaluation at the committed point `(x_{k+1}, y_{k+1})`. -/
def d2EvN (k : ℕ) : Vals d2Sig := d2Eval (d2Pt (zX (k + 1)) (d2Y (k + 1)))

/-- Major `k`'s answers. -/
def d2A (k : ℕ) : Ans d2Sig :=
  { kf := true,
    resid := rv (max (max |1 + zLam k * (1 + 2 * zX k)| (d2G (d2Y k))) (zX k + zX k ^ 2)),
    converged := false, within := false, polish := none, best := (), rbBest := (), limit := none,
    budgetBest := false, token := false, qctx := (), qf := true, b2 := none, eqbB := false,
    dropB := false, hf := none, s1 := false, s2 := false, s3 := false, qs := d2Qs k,
    inBoxTol := false, eg := false, lad := ⟨false, false, none, d2QsInf⟩, warmNonempty := false,
    regDiffers := false, evF1 := d2EvN k, evT := d2EvN k, zeroed := false,
    predT := rv (d2Pred k), predF1 := rv (d2Pred k), predFl := rv (d2Pred k), eqbOn := false,
    eqbSuspect := false,
    eqbZ := false, ovr := false, socA := ⟨.optimal, none, d2Eval (d2Pt 0 0), (), 0, 0⟩,
    srX := d2Pt 0 0, srEv := d2Eval (d2Pt 0 0), srParentOk := false, eqbRung := none, tokC := false,
    evC := d2EvN k, lamC := (fun _ => zLam (k + 1), 0), cb := false }

/-- The initial state: `(1/4, 1)`, `f = 1`, `h = 5/16`, `Δ = 1`, `λ = 0`. -/
def d2S0 : DState d2Sig :=
  { iter := 0, x := d2Pt (1 / 4) 1, lamE := 0, lamI := 0, ev := d2Eval (d2Pt (1 / 4) 1),
    Δ := ((1 : ℝ) : Radius), funnel := ⟨0, 0, false, false, false⟩, rej := 0, counted := 0,
    qpFail := 0, rungs := ∅, pending := none, fp := none, stale := true, haveSeed := false,
    atStart := true, started := false, seed := (), qp := (), resto := ⟨0, 0, false⟩,
    stepsAccepted := 0, spentResto := 0, rollback := none, fs := none, eqb := false,
    latch := ⟨false, false, false⟩, best := () }

/-- The run at the base configuration `c`: major `k` commits the QP step from `d2S c k` (the
`accept` constructor's writes). The writes read no iteration budget. -/
def d2S (c : Cfg) : ℕ → DState d2Sig
  | 0 => d2S0
  | k + 1 =>
    commitState c (optS c (d2S c k) (d2A k)) (d2A k) ((optS c (d2S c k) (d2A k)).x + d2Step k)
      (if (vOut c (d2S c k) (d2A k)).socApplied then (d2A k).socA.seed else (qsE (d2A k)).seed)
      false (qsE (d2A k)).regionLimited (vOut c (d2S c k) (d2A k)).ctx
      (decide ((vOut c (d2S c k) (d2A k)).v = .acceptH)) (vOut c (d2S c k) (d2A k)).F

theorem d2_qsE (k : ℕ) : qsE (d2A k) = d2Qs k := by simp [qsE, d2A]

theorem d2Eval_h (a b : ℝ) (ha : 0 < a) : (d2Eval (d2Pt a b)).h = rv (a + a ^ 2) := by
  simp only [d2Eval, d2Px_pt]
  rw [abs_of_pos (by positivity)]

theorem d2Eval_f (a b : ℝ) : (d2Eval (d2Pt a b)).f = rv (a + d2Phi b) := rfl

/-- The step's inf-norm is at most `1` (`|p_x| ≤ 1/4`, `|p_y| ≤ y ≤ 1`). -/
theorem d2Step_norm_le (k : ℕ) : ‖d2Step k‖ ≤ 1 := by
  obtain ⟨x0, x1⟩ := zX_bd k
  obtain ⟨p0, p1⟩ := zStep_bd x0
  obtain ⟨y0, y1⟩ := d2Y_bd k
  obtain ⟨q0, q1⟩ := d2Ys_bd y0
  refine norm_d2Pt_le zero_le_one ?_ ?_
  · rw [abs_of_neg (by linarith)]; linarith
  · rw [abs_of_neg q1]; linarith

/-- The step lies strictly inside the radius `Δ = 1` (the support of the recorded
`regionLimited = false`): `|p_x| ≤ 1/4`, `|p_y| = g/H < 1`. -/
theorem d2_step_inside (k : ℕ) : ‖d2Step k‖ < 1 := by
  obtain ⟨x0, x1⟩ := zX_bd k
  obtain ⟨p0, p1⟩ := zStep_bd x0
  obtain ⟨y0, y1⟩ := d2Y_bd k
  have hH := d2H_pos (d2Y k)
  have hgH : d2G (d2Y k) < d2H (d2Y k) := by unfold d2G d2H; nlinarith [pow_pos y0 2, pow_pos y0 3]
  refine (pi_norm_lt_iff one_pos).mpr fun i => ?_
  fin_cases i
  · show ‖zStep (zX k)‖ < 1
    rw [Real.norm_eq_abs, abs_of_neg (by linarith)]; linarith
  · show ‖d2Ys (d2Y k)‖ < 1
    rw [Real.norm_eq_abs, abs_of_neg (d2Ys_bd y0).2]
    unfold d2Ys
    rw [neg_div, neg_neg, div_lt_one hH]
    exact hgH

/-- **The zero-step test fails** whenever `qpFeasTol < |p_y|`. -/
theorem d2_notZero (qt : ℝ) (k : ℕ) (hq : qt < |d2Ys (d2Y k)|) (cfg : Cfg)
    (hc : cfg.qpFeasTol = qt) : ¬ ZeroStep cfg (qsE (d2A k)) := by
  rintro ⟨-, v, hv, hle⟩
  rw [d2_qsE] at hv
  simp only [d2Qs, Option.some.injEq] at hv
  subst hv
  have h1 : max 1 ‖d2Step k‖ = 1 := max_eq_left (d2Step_norm_le k)
  rw [h1, mul_one, hc] at hle
  have h2 := abs_le_norm_d2Pt (zStep (zX k)) (d2Ys (d2Y k))
  change |d2Ys (d2Y k)| ≤ ‖d2Step k‖ at h2
  linarith

theorem d2Ys_abs_pos (k : ℕ) : 0 < |d2Ys (d2Y k)| :=
  abs_pos.mpr (d2Ys_bd (d2Y_bd k).1).2.ne

/-- At tolerance zero the zero-step test never fires. -/
theorem d2_notZero0 (k : ℕ) (cfg : Cfg) (hc : cfg.qpFeasTol = 0) : ¬ ZeroStep cfg (qsE (d2A k)) :=
  d2_notZero 0 k (d2Ys_abs_pos k) cfg hc

/-! ## 3. The run, by an invariant -/

theorem d2_prelude_id (cfg : Cfg) (q : DState d2Sig) (a : Ans d2Sig) (hst : q.started = true)
    (hfs : q.fs = none) (hp : a.polish = none) : preludeState cfg q a = q := by
  cases q
  simp only at hst hfs
  subst hst hfs
  simp only [preludeState, seedState, watchState, hp, ite_true]
  rfl

theorem d2_ptest (cfg : Cfg) (s : DState d2Sig) (a : Ans d2Sig) (hkf : a.kf = true)
    (hc : a.converged = false) (hl : (preludeState cfg s a).latch.intr = false)
    (ht : a.token = false) (hlim : a.limit = none)
    (hit : (preludeState cfg s a).iter + (preludeState cfg s a).spentResto < cfg.maxIter) :
    Ptest cfg (preludeState cfg s a) a := by
  refine ⟨hkf, ?_⟩
  rintro (h | ⟨-, h | h⟩ | h | h)
  · rw [hc] at h; cases h
  · rw [hl] at h; cases h
  · rw [ht] at h; cases h
  · rw [hlim] at h; cases h
  · exact absurd h (Nat.not_le.mpr hit)

/-- The fields of the run's state at major `k` that the next major reads. -/
def D2Inv (k : ℕ) (s : DState d2Sig) : Prop :=
  s.x = d2Pt (zX k) (d2Y k) ∧ s.ev = d2Eval (d2Pt (zX k) (d2Y k)) ∧ s.fs = none ∧ s.iter = k ∧
    s.spentResto = 0 ∧ s.latch = ⟨false, false, false⟩ ∧ s.funnel.full = false ∧
    s.Δ = ((1 : ℝ) : Radius) ∧ s.eqb = false ∧ s.lamE = (fun _ => zLam k)

/-- The post-prelude state at major `k`: `D2Inv`, started, the width `τ = 100`. -/
def D2Pre (k : ℕ) (Q : DState d2Sig) : Prop :=
  D2Inv k Q ∧ Q.started = true ∧ Q.funnel.τ = 100 ∧ Q.funnel.init = true

theorem d2_inv0 (c : Cfg) : D2Inv 0 (d2S c 0) := ⟨rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl⟩

theorem d2_pre0 (cfg : Cfg) (hK : cfg.K = cmK) (hw : cfg.warmIngest = false) (c : Cfg) :
    D2Pre 0 (preludeState cfg (d2S c 0) (d2A 0)) := by
  have hseed : seedState cfg (d2S c 0) =
      { d2S0 with funnel := ⟨100, 100, false, true, false⟩, started := true } := by
    have hr : FunnelSt.reset cfg.K (d2S0.ev.h.toR) d2S0.funnel = ⟨100, 100, false, true, false⟩ := by
      have hh : d2S0.ev.h = rv (1 / 4 + (1 / 4) ^ 2) := d2Eval_h _ _ (by norm_num)
      rw [hK, hh, rv_toR]
      simp only [FunnelSt.reset, cmK, d2S0]
      norm_num
    unfold seedState
    simp only [show (d2S c 0).started = false from rfl, Bool.false_eq_true, ite_false, hw]
    show { d2S0 with funnel := FunnelSt.reset cfg.K (d2S0.ev.h.toR) d2S0.funnel, started := true } = _
    rw [hr]
  have hpre : preludeState cfg (d2S c 0) (d2A 0) =
      { d2S0 with funnel := ⟨100, 100, false, true, false⟩, started := true } := by
    unfold preludeState
    simp only
    rw [hseed, watchState_none _ rfl]
    rfl
  rw [hpre]
  exact ⟨⟨rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl⟩, rfl, rfl, rfl⟩

theorem d2_pre_succ (cfg c : Cfg) (k : ℕ) (hI : D2Pre (k + 1) (d2S c (k + 1))) :
    D2Pre (k + 1) (preludeState cfg (d2S c (k + 1)) (d2A (k + 1))) := by
  rw [d2_prelude_id cfg _ _ hI.2.1 hI.1.2.2.1 rfl]; exact hI

theorem d2_optS (cfg c : Cfg) (k : ℕ) :
    (optS cfg (d2S c k) (d2A k)).x = (preludeState cfg (d2S c k) (d2A k)).x ∧
    (optS cfg (d2S c k) (d2A k)).ev = (preludeState cfg (d2S c k) (d2A k)).ev ∧
    (optS cfg (d2S c k) (d2A k)).funnel = (preludeState cfg (d2S c k) (d2A k)).funnel ∧
    (optS cfg (d2S c k) (d2A k)).fs = (preludeState cfg (d2S c k) (d2A k)).fs ∧
    (optS cfg (d2S c k) (d2A k)).latch = (preludeState cfg (d2S c k) (d2A k)).latch ∧
    (optS cfg (d2S c k) (d2A k)).iter = (preludeState cfg (d2S c k) (d2A k)).iter ∧
    (optS cfg (d2S c k) (d2A k)).spentResto = (preludeState cfg (d2S c k) (d2A k)).spentResto ∧
    (optS cfg (d2S c k) (d2A k)).started = (preludeState cfg (d2S c k) (d2A k)).started ∧
    (optS cfg (d2S c k) (d2A k)).Δ = (preludeState cfg (d2S c k) (d2A k)).Δ ∧
    (dispS cfg (d2S c k) (d2A k)).x = (preludeState cfg (d2S c k) (d2A k)).x ∧
    ((preludeState cfg (d2S c k) (d2A k)).eqb = false → (optS cfg (d2S c k) (d2A k)).eqb = false) := by
  obtain ⟨h1, h2, h3, h4, h5, h6, h7, h8, h9⟩ :=
    build_fields (a := d2A k) rfl (preludeState cfg (d2S c k) (d2A k))
  simp only [optS, optState, dispS, preDispS, dispatchState, qpState]
  refine ⟨h1, h2, h3, h4, h5, h6, h7, h8, h9, h1, fun he => ?_⟩
  unfold buildState
  simp only [show (d2A k).b2 = none from rfl]
  split_ifs
  · rfl
  · exact he

/-- The `y`-part of the actual decrease at the Newton step dominates its model decrease. -/
theorem d2Phi_newton (y : ℝ) (hy : 0 < y) :
    d2My y (d2Ys y) ≤ d2Phi y - d2Phi (y + d2Ys y) := by
  rw [d2Phi_add]
  obtain ⟨q0, q1⟩ := d2Ys_bd hy
  have hq3 : d2Ys y ^ 3 ≤ 0 := by
    have : d2Ys y ^ 3 = d2Ys y * d2Ys y ^ 2 := by ring
    rw [this]; exact mul_nonpos_of_nonpos_of_nonneg q1.le (sq_nonneg _)
  have h4 : 0 ≤ y + d2Ys y / 4 := by linarith
  have : y * d2Ys y ^ 3 + d2Ys y ^ 4 / 4 = d2Ys y ^ 3 * (y + d2Ys y / 4) := by ring
  nlinarith [mul_nonpos_of_nonpos_of_nonneg hq3 h4]

/-- **Major `k`'s judge: an f-type acceptance, the width kept.** -/
theorem d2_judge (cfg c : Cfg) (hK : cfg.K = cmK) (k : ℕ)
    (hP : D2Pre k (preludeState cfg (d2S c k) (d2A k))) :
    judge cfg.K (optS cfg (d2S c k) (d2A k)).funnel
        (mainCtx (preludeState cfg (d2S c k) (d2A k)) (optS cfg (d2S c k) (d2A k)) (d2A k)) =
      (.acceptF, .none, { (optS cfg (d2S c k) (d2A k)).funnel with
          τLast := (optS cfg (d2S c k) (d2A k)).funnel.τ, judged := true }) := by
  obtain ⟨⟨-, hev, -, -, -, -, hfull, -⟩, -, hτ, -⟩ := hP
  obtain ⟨-, hE, hF, -⟩ := d2_optS cfg c k
  obtain ⟨x0, x1⟩ := zX_bd k
  obtain ⟨x0', x1'⟩ := zX_bd (k + 1)
  obtain ⟨p0, p1⟩ := zStep_bd x0
  obtain ⟨q0, q1⟩ := zPred_bd k
  obtain ⟨y0, y1⟩ := d2Y_bd k
  have hm0 : 0 ≤ d2My (d2Y k) (d2Ys (d2Y k)) := by
    have := d2My_nonneg (Δ := 1) y0 zero_le_one; rwa [d2Qy_one y0 y1] at this
  have hxs : zX (k + 1) = zX k + zStep (zX k) := rfl
  have hys : d2Y (k + 1) = d2Y k + d2Ys (d2Y k) := rfl
  rw [hK]
  refine judge_acceptF (fo := zX k + d2Phi (d2Y k)) (fn := zX (k + 1) + d2Phi (d2Y (k + 1)))
    (ho := zX k + zX k ^ 2) (hn := zX (k + 1) + zX (k + 1) ^ 2) (p := d2Pred k)
    ?_ ?_ ?_ ?_ ?_ ?_ ?_ ?_ ?_
  · show (optS cfg (d2S c k) (d2A k)).ev.f.fin = _; rw [hE, hev]; exact rv_fin _
  · exact rv_fin _
  · show (preludeState cfg (d2S c k) (d2A k)).ev.h.fin = _; rw [hev, d2Eval_h _ _ x0]; exact rv_fin _
  · show (d2EvN k).h.fin = _; rw [d2EvN, d2Eval_h _ _ x0']; exact rv_fin _
  · exact rv_fin _
  · rw [hF]; exact hfull
  · rw [hF, hτ]; nlinarith
  · -- switching: `0.999·h_k² ≤ |p_x| ≤ zPred ≤ pred`
    show 999 / 1000 * (zX k + zX k ^ 2) * (zX k + zX k ^ 2) ≤ d2Pred k
    have hd : 0 < 1 + 2 * zX k := by linarith
    have he : -zStep (zX k) = (zX k + zX k ^ 2) / (1 + 2 * zX k) := by unfold zStep; ring
    have hq : 0 < zX k + zX k ^ 2 := z_h_pos k
    have hqd : (zX k + zX k ^ 2) * (1 + 2 * zX k) ≤ 15 / 32 := by nlinarith
    have hsw : 999 / 1000 * (zX k + zX k ^ 2) * (zX k + zX k ^ 2) ≤ -zStep (zX k) := by
      rw [he, le_div_iff₀ hd]
      nlinarith
    unfold d2Pred
    linarith
  · -- Armijo
    show 1 / 10000 * d2Pred k ≤ zX k + d2Phi (d2Y k) - (zX (k + 1) + d2Phi (d2Y (k + 1)))
    have hy := d2Phi_newton (d2Y k) y0
    rw [← hys] at hy
    rw [hxs]
    unfold d2Pred
    nlinarith

/-- After major `k` the next state is the next iterate, the width kept. -/
theorem d2_next (ft ot qt : ℝ) (k : ℕ) (hZ : ¬ ZeroStep (d2B ft ot qt) (qsE (d2A k)))
    (hP : D2Pre k (preludeState (d2B ft ot qt) (d2S (d2B ft ot qt) k) (d2A k))) :
    D2Pre (k + 1) (d2S (d2B ft ot qt) (k + 1)) := by
  set c := d2B ft ot qt with hc
  have hJ := d2_judge c c rfl k hP
  obtain ⟨⟨hx, hev, hfs, hit, hsp, hlat, hfull, hΔ, heqb, -⟩, hst, hτ, hinit⟩ := hP
  obtain ⟨ox, oev, oF, ofs, olat, oit, osp, ost, oΔ, -, oeqb⟩ := d2_optS c c k
  obtain ⟨-, -, h3, -⟩ := vOut_plain (cfg := c) (s := d2S c k) (a := d2A k) rfl rfl hZ rfl
  rw [hJ] at h3
  have hng : ¬ GrowsP c.growth false (qsE (d2A k)).regionLimited
      (optS c (d2S c k) (d2A k)).Δ (vOut c (d2S c k) (d2A k)).ctx.pred
      (Rd.sub (optS c (d2S c k) (d2A k)).ev.f (vOut c (d2S c k) (d2A k)).ctx.fNew)
      (decide ((vOut c (d2S c k) (d2A k)).v = .acceptH)) := fun hg => by
    have := hg.2.1; rw [d2_qsE] at this; simp [d2Qs] at this
  rw [d2S]
  refine ⟨⟨?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_⟩, ?_, ?_, ?_⟩ <;> simp only [commitState]
  · rw [ox, hx, d2Step, d2Pt_add]; rfl
  · rfl
  · rw [ofs, hfs]
  · rw [oit, hit]
  · rw [osp, hsp]
  · rw [olat, hlat]; rfl
  · rw [h3]; show (optS c (d2S c k) (d2A k)).funnel.full = false; rw [oF, hfull]
  · rw [ite_eq_right hng, oΔ, hΔ]
  · exact oeqb heqb
  · rfl
  · rw [ost, hst]
  · rw [h3]; show (optS c (d2S c k) (d2A k)).funnel.τ = 100; rw [oF, hτ]
  · rw [h3]; show (optS c (d2S c k) (d2A k)).funnel.init = true; rw [oF, hinit]

/-- The invariant at every state after the first major, up to `N`, when the zero-step test does
not fire before `N`. -/
theorem d2_inv_all (ft ot qt : ℝ) (N : ℕ)
    (hZ : ∀ k < N, ¬ ZeroStep (d2B ft ot qt) (qsE (d2A k))) :
    ∀ k < N, D2Pre (k + 1) (d2S (d2B ft ot qt) (k + 1)) := by
  intro k hk
  induction k with
  | zero => exact d2_next ft ot qt 0 (hZ 0 hk) (d2_pre0 _ rfl rfl _)
  | succ k ih =>
    exact d2_next ft ot qt (k + 1) (hZ (k + 1) hk) (d2_pre_succ _ _ k (ih (by omega)))

/-- The post-prelude state at every major up to `N`. -/
theorem d2_pre_all (ft ot qt : ℝ) (N : ℕ)
    (hZ : ∀ k < N, ¬ ZeroStep (d2B ft ot qt) (qsE (d2A k)))
    (cfg : Cfg) (hK : cfg.K = cmK) (hw : cfg.warmIngest = false) :
    ∀ k ≤ N, D2Pre k (preludeState cfg (d2S (d2B ft ot qt) k) (d2A k))
  | 0, _ => d2_pre0 cfg hK hw _
  | k + 1, hk => d2_pre_succ cfg _ k (d2_inv_all ft ot qt N hZ k (by omega))

/-- The state at every major up to `N`: `D2Inv`. -/
theorem d2_inv (ft ot qt : ℝ) (N : ℕ) (hZ : ∀ k < N, ¬ ZeroStep (d2B ft ot qt) (qsE (d2A k))) :
    ∀ k ≤ N, D2Inv k (d2S (d2B ft ot qt) k)
  | 0, _ => d2_inv0 _
  | k + 1, hk => (d2_inv_all ft ot qt N hZ k (by omega)).1

/-- The run's writes read no iteration budget. -/
theorem d2S_succ_eq (ft ot qt : ℝ) (M k : ℕ) : d2S (d2B ft ot qt) (k + 1) =
    commitState (d2BM ft ot qt M) (optS (d2BM ft ot qt M) (d2S (d2B ft ot qt) k) (d2A k)) (d2A k)
      ((optS (d2BM ft ot qt M) (d2S (d2B ft ot qt) k) (d2A k)).x + d2Step k)
      (if (vOut (d2BM ft ot qt M) (d2S (d2B ft ot qt) k) (d2A k)).socApplied then (d2A k).socA.seed
        else (qsE (d2A k)).seed)
      false (qsE (d2A k)).regionLimited (vOut (d2BM ft ot qt M) (d2S (d2B ft ot qt) k) (d2A k)).ctx
      (decide ((vOut (d2BM ft ot qt M) (d2S (d2B ft ot qt) k) (d2A k)).v = .acceptH))
      (vOut (d2BM ft ot qt M) (d2S (d2B ft ot qt) k) (d2A k)).F :=
  rfl

/-- **Major `k` at a budget `M > k`: `ACCEPT/F·COMMIT`**, whenever the zero-step test does not fire
up to major `k`. -/
theorem d2_major (ft ot qt : ℝ) (N M k : ℕ) (hZ : ∀ k < N, ¬ ZeroStep (d2B ft ot qt) (qsE (d2A k)))
    (hkN : k < N) (hk : k < M) :
    MajorAns (d2BM ft ot qt M) d2O (.accept .f .commit) (d2S (d2B ft ot qt) k)
      (.cont (d2S (d2B ft ot qt) (k + 1))) (d2A k) := by
  set c := d2B ft ot qt with hc
  set C := d2BM ft ot qt M with hC
  have hZk : ¬ ZeroStep C (qsE (d2A k)) := hZ k hkN
  have hP := d2_pre_all ft ot qt N hZ C rfl rfl k hkN.le
  have hJ := d2_judge C c rfl k hP
  obtain ⟨⟨hx, -, hfs, hit, hsp, hlat, -⟩, -⟩ := hP
  obtain ⟨-, -, -, ofs, olat, -, -, -, -, dx, -⟩ := d2_optS C c k
  obtain ⟨h1, -, -, hsoc, hsr, hxT, -⟩ := vOut_plain (cfg := C) (s := d2S c k) (a := d2A k) rfl
    rfl hZk rfl
  rw [hJ] at h1
  have hok : AnsOk C d2O (d2S c k) (d2A k) := by
    refine ⟨fun _ => trivial,
      fun _ => ⟨by simp [d2A, d2Qs], by simp [d2A, d2Qs], by simp [d2A, d2Qs]⟩,
      fun h => absurd h.2.1 (by simp [d2A]), fun h => absurd h.2.1 (by simp [hC, d2BM, d2B, cmCfg]),
      fun _ v hv => ?_, fun h => absurd h.2.2.1 (by simp [hC, d2BM, d2B, cmCfg]),
      bx8_of_isSome (by rw [d2_qsE]; rfl)⟩
    rw [show (qsV C (d2S c k) (d2A k)).p = (qsE (d2A k)).p from rfl, d2_qsE] at hv
    simp only [d2Qs, Option.some.injEq] at hv
    subst hv
    show (d2A k).evT = d2Eval ((dispS C (d2S c k) (d2A k)).x + d2Step k)
    rw [dx, hx, d2Step, d2Pt_add]; rfl
  have hPo : Popt C (d2S c k) (d2A k) := by
    refine ⟨⟨⟨d2_ptest _ _ _ rfl rfl (by rw [hlat]) rfl rfl ?_, rfl, rfl, rfl⟩, Or.inl rfl,
      by rw [d2_qsE]; rfl⟩, fun h => hZk h.1⟩
    rw [hit, hsp]; show k + 0 < M; omega
  have hC0 : ¬ C0 (optS C (d2S c k) (d2A k)) (d2A k) := by
    rw [C0, olat, hlat]
    rintro (h | h)
    · simp [pushLatch, d2A] at h
    · simp [d2A] at h
  refine majorAns_accept (xC := (optS C (d2S c k) (d2A k)).x + d2Step k) hok hPo
    (by rw [h1]; rfl) ?_ (by rw [ite_eq_right hC0]) ?_ ?_
  · rw [hxT, d2_qsE]; rfl
  · have hfs' : ¬ ((optS C (d2S c k) (d2A k)).fs.isSome = true ∧
        (vOut C (d2S c k) (d2A k)).rc = .none) := fun h => by rw [ofs, hfs] at h; simp at h
    rw [acceptKind, hsoc, hsr, ite_eq_right (by simp), ite_eq_right (by simp),
      ite_eq_right hZk, ite_eq_right hfs', h1]
    rfl
  · rw [ite_eq_right (by decide), d2S_succ_eq ft ot qt M k]

/-- The run's answers conform (EV-4, EV-8). -/
theorem d2_refConform (cfg : Cfg) (hsoc : cfg.soc = false) (hrole : cfg.role = .main) (s : DState d2Sig)
    (k : ℕ) : RefConform cfg s (d2A k) := by
  refine refConform_of hsoc hrole rfl (fun h => absurd h.2.2 (by rw [d2_qsE]; simp [d2Qs])) ?_
  have he : ∀ v : Vec d2Sig.n, ∀ h, (d2Eval v).h.fin = some h → 0 ≤ h := fun v h hh => by
    simp only [d2Eval, rv_fin, Option.some.injEq] at hh
    rw [← hh]; exact abs_nonneg _
  rintro v (rfl | rfl | rfl | rfl | rfl | ⟨x, hx⟩) h hh
  · exact he _ h hh
  · exact he _ h hh
  · exact he _ h hh
  · exact he _ h hh
  · exact he _ h hh
  · simp [d2A] at hx

/-! ## 4. The common hypotheses -/

theorem d2_valid (ft ot qt : ℝ) (M : ℕ) : (d2BM ft ot qt M).Valid :=
  ⟨by norm_num [d2BM, d2B, cmCfg], WithTop.coe_le_coe.mpr (by norm_num [d2BM, d2B, cmCfg]),
    WithTop.coe_le_coe.mpr (by norm_num [d2BM, d2B, cmCfg]),
    fun _ => WithTop.coe_le_coe.mpr (by norm_num [d2BM, d2B, cmCfg])⟩

theorem d2_valid0 (ft ot qt : ℝ) : (d2B ft ot qt).Valid :=
  ⟨by norm_num [d2B, cmCfg], WithTop.coe_le_coe.mpr (by norm_num [d2B, cmCfg]),
    WithTop.coe_le_coe.mpr (by norm_num [d2B, cmCfg]),
    fun _ => WithTop.coe_le_coe.mpr (by norm_num [d2B, cmCfg])⟩

theorem d2_qp14 : QP_14 d2O := ⟨fun _ _ h hp => h.2.1 hp, fun _ _ _ h hp => h.2.2.1 hp⟩

theorem d2_qp15 : QP_15 d2O := ⟨fun _ _ h ho => h.2.2 ho, fun _ _ _ h hu => h.2.2.2 hu⟩

theorem d2_rs22 : RS_22 d2O := fun _ _ h => h.2

theorem d2_init (cfg : Cfg) (hΔ : cfg.Δinit = ((1 : ℝ) : Radius)) (c : Cfg) : Init cfg (d2S c 0) :=
  ⟨rfl, Or.inl hΔ.symm, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl,
    rfl⟩

theorem d2_hnn0 (c : Cfg) : HNN (d2S c 0) := by
  refine ⟨fun h hh => ?_, fun r hr => ?_, fun w hw => ?_⟩
  · simp only [d2S, d2S0, d2Eval, rv_fin, Option.some.injEq] at hh
    rw [← hh]; exact abs_nonneg _
  · cases hr
  · cases hw

/-- EQ-9 conformance with `on = id` (every basis is off), at a major whose zero-step test fails. -/
theorem d2_eqb (cfg : Cfg) (s : DState d2Sig) (k : ℕ) (hZ : ¬ ZeroStep cfg (qsE (d2A k))) :
    EqbConform id cfg s (d2A k) where
  rebuild _ h := absurd h (by show ¬ (false = true); decide)
  rung b h _ := by simp [d2A] at h
  view hz _ := absurd hz hZ
  handOff h := absurd h.1 hZ

/-- The leaf of every major. -/
def d2Leaf : ℕ → Leaf := fun _ => .accept .f .commit

/-- `RegimeU` and `Regime5` at a major whose post-prelude state is `D2Pre` and whose zero-step test
fails. -/
theorem d2_reg5 (cfg : Cfg) (hsoc : cfg.soc = false) (hrole : cfg.role = .main) (s : DState d2Sig)
    (k : ℕ) (hZ : ¬ ZeroStep cfg (qsE (d2A k))) (hP : D2Pre k (preludeState cfg s (d2A k))) :
    Regime5 cfg (d2Leaf k) s (d2A k) := by
  obtain ⟨-, -, -, hsoc', hsr, -⟩ := vOut_plain (cfg := cfg) (s := s) (a := d2A k) hsoc hrole hZ rfl
  refine ⟨⟨fun h => by simp [d2A] at h, fun h => by simp [ExcAt, d2Leaf] at h, fun h => ?_⟩,
    by simp [d2Leaf, Leaf.label], by simp [d2Leaf, Leaf.label],
    by simp [elasticApplied, d2A, d2Qs], hsoc', hsr,
    fun r => ⟨by simp [d2Leaf], by simp [d2Leaf]⟩, fun h => absurd h (by simp [d2Leaf, Leaf.label])⟩
  have := h.2.1
  rw [hP.1.2.2.1] at this
  cases this

/-! ## 5. The measures and the trial map -/

theorem measV_d2Pt {a b : ℝ} (ha : 0 < a) :
    (measV (d2Eval (d2Pt a b))).θ = a + a ^ 2 ∧ (measV (d2Eval (d2Pt a b))).φ = a + d2Phi b := by
  simp only [measV, d2Eval, d2Px_pt, d2Py_pt, rv_toR]
  rw [abs_of_pos (by positivity), max_eq_right (by positivity)]
  simp

/-- The linearised row is solved exactly: `c(x + p) = p²`. -/
theorem zStep_c {x : ℝ} (hx : 0 < x) : (x + zStep x) + (x + zStep x) ^ 2 = zStep x ^ 2 := by
  have hd : (1 + 2 * x) ≠ 0 := by linarith
  unfold zStep
  field_simp
  ring

/-- **The trial map from offset `o`**: at erased point `j` (state `s = o + j`) and radius `Δ`, the
radius-`Δ` QP's own answer whenever the QP is feasible (`|p_x| ≤ Δ`): the `x`-step is the one
solution of the linearised row, the `y`-step is the clipped Newton step `max(-g/H, -Δ)`, and `pred`
is the QP model's decrease at the state's own multiplier. At `Δ < |p_x|` the QP is infeasible and
the value is NOT a QP answer; no row reads it there (the rows' gate `θ ≤ Δ`, `|p_x| ≤ θ`). The
criticality value is the tangential gradient `|∂f/∂y| = y + y³`. -/
def d2T (o : ℕ) : TrialMap d2Sig where
  trial j Δ := (d2Pt (zX (o + j + 1)) (d2Y (o + j) + d2Qy (d2Y (o + j)) Δ),
    d2Eval (d2Pt (zX (o + j + 1)) (d2Y (o + j) + d2Qy (d2Y (o + j)) Δ)))
  pred j Δ := zPred (o + j) + d2My (d2Y (o + j)) (d2Qy (d2Y (o + j)) Δ)
  crit j := d2G (d2Y (o + j))
  crit_nonneg j := by have := (d2Y_bd (o + j)).1; unfold d2G; positivity

/-! ## 6. The rows, at every state -/

theorem d2_sw (k : ℕ) :
    999 / 1000 * (zX k + zX k ^ 2) ^ 2 ≤ -zStep (zX k) := by
  obtain ⟨x0, x1⟩ := zX_bd k
  have hd : 0 < 1 + 2 * zX k := by linarith
  have he : -zStep (zX k) = (zX k + zX k ^ 2) / (1 + 2 * zX k) := by unfold zStep; ring
  have hq : 0 < zX k + zX k ^ 2 := z_h_pos k
  have hqd : (zX k + zX k ^ 2) * (1 + 2 * zX k) ≤ 15 / 32 := by nlinarith
  rw [he, le_div_iff₀ hd]
  nlinarith

/-- `|p_x| ≤ h`. -/
theorem zStep_le_h (k : ℕ) : -zStep (zX k) ≤ zX k + zX k ^ 2 := by
  obtain ⟨x0, -⟩ := zX_bd k
  have := (zStep_bd x0).2
  nlinarith

/-- **Switching at every radius**: `δ·h² ≤ pred(Δ)` for every `Δ ≥ 0`. -/
theorem d2_switch_all (s : ℕ) {Δ : ℝ} (hΔ : 0 ≤ Δ) :
    999 / 1000 * (zX s + zX s ^ 2) ^ 2 ≤ zPred s + d2My (d2Y s) (d2Qy (d2Y s) Δ) := by
  have h1 := d2_sw s
  have h2 := (zPred_bd s).1
  have h3 := d2My_nonneg (d2Y_bd s).1 hΔ
  linarith

/-- **L3, the band row** (`c₁ = ½`, `κH = 4`), at every radius `Δ > 0`. -/
theorem d2_L3 (s : ℕ) {Δ : ℝ} (hΔ : 0 < Δ) :
    1 / 2 * (d2G (d2Y s) * min (d2G (d2Y s) / (1 + 4)) Δ) ≤ zPred s + d2My (d2Y s) (d2Qy (d2Y s) Δ) := by
  have h1 := d2My_cauchy (d2Y_bd s).1 (d2Y_bd s).2 hΔ
  have h2 := (zPred_bd s).1
  have h3 := (zStep_bd (zX_bd s).1).1
  linarith

/-- **L3, the above-`ν` row** (`ν = 1`). -/
theorem d2_L3hi (s : ℕ) {Δ : ℝ} (hΔ : 1 < Δ) :
    1 / 2 * (d2G (d2Y s) * min (d2G (d2Y s) / (1 + 4)) 1) ≤ zPred s + d2My (d2Y s) (d2Qy (d2Y s) Δ) := by
  refine le_trans ?_ (d2_L3 s (by linarith))
  have hg : 0 ≤ d2G (d2Y s) := by have := (d2Y_bd s).1; unfold d2G; positivity
  have : min (d2G (d2Y s) / (1 + 4)) 1 ≤ min (d2G (d2Y s) / (1 + 4)) Δ := min_le_min le_rfl hΔ.le
  nlinarith [mul_le_mul_of_nonneg_left this hg]

/-- **L7f** (`n = 1`, `M = 9/4`) on the gated band `h ≤ Δ ≤ 1`. -/
theorem d2_L7f (s : ℕ) {Δ : ℝ} (hΔ0 : 0 < Δ) (hθ : 1 * (zX s + zX s ^ 2) ≤ Δ) (hΔ1 : Δ ≤ 1) :
    zPred s + d2My (d2Y s) (d2Qy (d2Y s) Δ) - 1 * (9 / 4) * Δ ^ 2 ≤
      (zX s + d2Phi (d2Y s)) - (zX (s + 1) + d2Phi (d2Y s + d2Qy (d2Y s) Δ)) := by
  obtain ⟨y0, -⟩ := d2Y_bd s
  obtain ⟨q1, q2, q3⟩ := d2Qy_bd (Δ := Δ) y0 hΔ0.le
  obtain ⟨l0, l1⟩ := zLam_bd s
  have hp := zStep_le_h s
  have hp0 := (zStep_bd (zX_bd s).1).1
  have hxs : zX (s + 1) = zX s + zStep (zX s) := rfl
  have hφ := d2Phi_add (d2Y s) (d2Qy (d2Y s) Δ)
  set q := d2Qy (d2Y s) Δ
  set p := zStep (zX s)
  have hpΔ : -p ≤ Δ := by linarith
  have hp2 : p ^ 2 ≤ Δ ^ 2 := by nlinarith
  have hq3 : d2Y s * q ^ 3 ≤ 0 := by
    have : q ^ 3 = q * q ^ 2 := by ring
    rw [this]; nlinarith [sq_nonneg q, mul_nonpos_of_nonpos_of_nonneg q3 (sq_nonneg q)]
  have hq4 : q ^ 4 ≤ Δ ^ 2 := by
    have h1 : q ^ 2 ≤ Δ ^ 2 := by nlinarith
    have h2 : Δ ^ 2 ≤ 1 := by nlinarith
    have : q ^ 4 = (q ^ 2) ^ 2 := by ring
    rw [this]; nlinarith [sq_nonneg q]
  unfold zPred
  rw [hxs]
  nlinarith [mul_le_mul_of_nonpos_left hp2 (show zLam s ≤ 0 from l1), sq_nonneg p]

/-- **L7h** (`½·n·m·M = 1`: `n = 1`, `m = 8/9`, `M = 9/4`) on the gated range `h ≤ Δ`. -/
theorem d2_L7h (s : ℕ) {Δ : ℝ} (hθ : 1 * (zX s + zX s ^ 2) ≤ Δ) :
    zX (s + 1) + zX (s + 1) ^ 2 ≤ 1 / 2 * 1 * (8 / 9) * (9 / 4) * Δ ^ 2 := by
  have hc := zStep_c (zX_bd s).1
  have hp := zStep_le_h s
  have hp0 := (zStep_bd (zX_bd s).1).1
  show zX s + zStep (zX s) + (zX s + zStep (zX s)) ^ 2 ≤ _
  rw [hc]
  nlinarith

/-! ## 7. Conformance, and the erased indices -/

/-- **The trial map conforms** at erased point `j` when `ι j = o + j` and `ι (j + 1) = o + j + 1`:
at the one tried radius (`Δ = 1`) its trial and `pred` are the QP's own answers. -/
theorem d2_conformAt (ft ot qt : ℝ) (N : ℕ) (hZ : ∀ k < N, ¬ ZeroStep (d2B ft ot qt) (qsE (d2A k)))
    (M o j : ℕ) {ι : ℕ → ℕ} (hι : ι j = o + j) (hι' : ι (j + 1) = o + j + 1) (hN : o + j < N) :
    ConformAt (d2BM ft ot qt M) (d2S (d2B ft ot qt)) d2Leaf d2A ι (d2T o) j := by
  intro k hk1 hk2 r hr
  rw [hι] at hk1; rw [hι'] at hk2
  have hk : k = o + j := by omega
  subst hk
  have hI := d2_inv ft ot qt N hZ (o + j) hN.le
  have hI' := d2_inv ft ot qt N hZ (o + j + 1) hN
  rw [hI.2.2.2.2.2.2.2.1] at hr
  have hr1 : r = 1 := (WithTop.coe_injective hr).symm
  subst hr1
  obtain ⟨y0, y1⟩ := d2Y_bd (o + j)
  refine ⟨fun h => absurd h (by simp [d2Leaf, Leaf.label]), fun _ => ⟨?_, ?_⟩⟩
  · show (d2Pt (zX (o + j + 1)) (d2Y (o + j) + d2Qy (d2Y (o + j)) 1),
        d2Eval (d2Pt (zX (o + j + 1)) (d2Y (o + j) + d2Qy (d2Y (o + j)) 1))) =
      ((d2S (d2B ft ot qt) (o + j + 1)).x, (d2S (d2B ft ot qt) (o + j + 1)).ev)
    rw [hI'.1, hI'.2.1, d2Qy_one y0 y1]; rfl
  · obtain ⟨-, -, -, -, -, -, hctx⟩ := vOut_plain (cfg := d2BM ft ot qt M)
      (s := d2S (d2B ft ot qt) (o + j)) (a := d2A (o + j)) rfl rfl (hZ (o + j) hN) rfl
    rw [hctx]
    show zPred (o + j) + d2My (d2Y (o + j)) (d2Qy (d2Y (o + j)) 1) = (d2A (o + j)).predT.toR
    rw [d2Qy_one y0 y1]
    show _ = (rv (d2Pred (o + j))).toR
    rw [rv_toR]; rfl

/-- **Each stretch is one major**: on this run every major commits at the same radius `Δ = 1`, and
the iterates are pairwise distinct, so a map that conforms at erased point `j` forces
`ι (j + 1) = ι j + 1` (two commits in one stretch would give one trial two distinct values). -/
theorem d2_iota_succ (ft ot qt : ℝ) (N : ℕ) (hZ : ∀ k < N, ¬ ZeroStep (d2B ft ot qt) (qsE (d2A k)))
    (M : ℕ) {ι : ℕ → ℕ} {T : TrialMap d2Sig} {j : ℕ} (hlt : ι j < ι (j + 1))
    (hN : ι (j + 1) ≤ N) (hT : ConformAt (d2BM ft ot qt M) (d2S (d2B ft ot qt)) d2Leaf d2A ι T j) :
    ι (j + 1) = ι j + 1 := by
  by_contra hne
  have h2 : ι j + 2 ≤ ι (j + 1) := by omega
  have hΔ1 := (d2_inv ft ot qt N hZ (ι j) (by omega)).2.2.2.2.2.2.2.1
  have hΔ2 := (d2_inv ft ot qt N hZ (ι j + 1) (by omega)).2.2.2.2.2.2.2.1
  have e1 := ((hT (ι j) le_rfl (by omega) 1 hΔ1).2 rfl).1
  have e2 := ((hT (ι j + 1) (by omega) (by omega) 1 hΔ2).2 rfl).1
  rw [e1] at e2
  have hx := congrArg (fun p : Pt d2Sig => d2Py p.1) e2
  simp only [proj] at hx
  rw [(d2_inv ft ot qt N hZ (ι j + 1) (by omega)).1,
    (d2_inv ft ot qt N hZ (ι j + 1 + 1) (by omega)).1, d2Py_pt, d2Py_pt] at hx
  exact absurd hx (d2Y_strictAnti (by omega : ι j + 1 < ι j + 1 + 1)).ne'

/-- The erased indices from `ι 0` on, when every stretch is one major. -/
theorem d2_iota (ft ot qt : ℝ) (N : ℕ) (hZ : ∀ k < N, ¬ ZeroStep (d2B ft ot qt) (qsE (d2A k)))
    (M' : ℕ) {ι : ℕ → ℕ} {T : TrialMap d2Sig} (M : ℕ) (hmono : ∀ j < M, ι j < ι (j + 1))
    (hN : ι M ≤ N) (hT : ∀ j < M, ConformAt (d2BM ft ot qt M') (d2S (d2B ft ot qt)) d2Leaf d2A ι T j) :
    ∀ j ≤ M, ι j = ι 0 + j := by
  have hle : ∀ i j, i ≤ j → j ≤ M → ι i ≤ ι j := by
    intro i j hij hjM
    induction j, hij using Nat.le_induction with
    | base => exact le_rfl
    | succ j hij ih => exact le_trans (ih (by omega)) (hmono j (by omega)).le
  intro j hj
  induction j with
  | zero => rfl
  | succ j ih =>
    rw [d2_iota_succ ft ot qt N hZ M' (hmono j (by omega)) (le_trans (hle (j + 1) M hj le_rfl) hN)
      (hT j (by omega)), ih (by omega)]
    ring

/-! ## 8. The rows on the erased points, in the criticality data's form -/

/-- The erased point `j` of a run whose erased indices are `ι j = o + j`, with the width `100`. -/
def d2Erased (o j : ℕ) : St (CX d2Sig) ℝ :=
  ⟨(j, (d2Pt (zX (o + j)) (d2Y (o + j)), d2Eval (d2Pt (zX (o + j)) (d2Y (o + j))))), 100⟩

theorem d2E_cur (o j : ℕ) :
    (curM (d2T o).toCrit.toLS (d2Erased o j)).θ = zX (o + j) + zX (o + j) ^ 2 ∧
      (curM (d2T o).toCrit.toLS (d2Erased o j)).φ = zX (o + j) + d2Phi (d2Y (o + j)) :=
  measV_d2Pt (zX_bd (o + j)).1

theorem d2E_trial (o j : ℕ) (Δ : ℝ) :
    (trialM (d2T o).toCrit.toLS (d2Erased o j) Δ).θ = zX (o + j + 1) + zX (o + j + 1) ^ 2 ∧
      (trialM (d2T o).toCrit.toLS (d2Erased o j) Δ).φ =
        zX (o + j + 1) + d2Phi (d2Y (o + j) + d2Qy (d2Y (o + j)) Δ) :=
  measV_d2Pt (zX_bd (o + j + 1)).1

theorem d2E_L3 (o j : ℕ) : ∀ Δ, 0 < Δ → 1 * (curM (d2T o).toCrit.toLS (d2Erased o j)).θ ≤ Δ →
    Δ ≤ 1 → Sq1Cert (1 / 2) 4 ((d2T o).toCrit.crit (d2Erased o j).x) Δ
      ((d2T o).toCrit.pred (d2Erased o j).x Δ) :=
  fun _ hΔ _ _ => d2_L3 (o + j) hΔ

theorem d2E_L3hi (o j : ℕ) : 1 * (curM (d2T o).toCrit.toLS (d2Erased o j)).θ ≤ 1 → ∀ Δ, 1 < Δ →
    Sq1Cert (1 / 2) 4 ((d2T o).toCrit.crit (d2Erased o j).x) 1
      ((d2T o).toCrit.pred (d2Erased o j).x Δ) :=
  fun _ _ hΔ => d2_L3hi (o + j) hΔ

theorem d2E_L7f (o j : ℕ) : ∀ Δ, 0 < Δ → 1 * (curM (d2T o).toCrit.toLS (d2Erased o j)).θ ≤ Δ →
    Δ ≤ 1 → (d2T o).toCrit.pred (d2Erased o j).x Δ - 1 * (9 / 4) * Δ ^ 2 ≤
      (curM (d2T o).toCrit.toLS (d2Erased o j)).φ -
        (trialM (d2T o).toCrit.toLS (d2Erased o j) Δ).φ := by
  intro Δ hΔ hθ hΔ1
  rw [(d2E_cur o j).1] at hθ
  rw [(d2E_cur o j).2, (d2E_trial o j Δ).2]
  exact d2_L7f (o + j) hΔ hθ hΔ1

theorem d2E_L7h (o j : ℕ) : ∀ Δ, 0 < Δ → 1 * (curM (d2T o).toCrit.toLS (d2Erased o j)).θ ≤ Δ →
    Δ ≤ 1 → (trialM (d2T o).toCrit.toLS (d2Erased o j) Δ).θ ≤ 1 / 2 * 1 * (8 / 9) * (9 / 4) * Δ ^ 2 := by
  intro Δ _ hθ _
  rw [(d2E_cur o j).1] at hθ
  rw [(d2E_trial o j Δ).1]
  exact d2_L7h (o + j) hθ

/-- The criticality value at every erased point is positive: `χ = y + y³ > 0`. -/
theorem d2E_crit_pos (o j : ℕ) : 0 < (d2T o).toCrit.crit (d2Erased o j).x := by
  have := (d2Y_bd (o + j)).1
  show 0 < d2G (d2Y (o + j)); unfold d2G; positivity

/-- Switching at every radius on the erased points (no h-type acceptance is possible). -/
theorem d2E_switch (o j : ℕ) {Δ : ℝ} (hΔ : 0 ≤ Δ) :
    cmP.δ * (curM (d2T o).toCrit.toLS (d2Erased o j)).θ ^ 2 ≤ (d2T o).toCrit.pred (d2Erased o j).x Δ := by
  rw [(d2E_cur o j).1]
  exact d2_switch_all (o + j) hΔ

end Witness2D

end

end SqpDriver

end GlobalizationProofs
