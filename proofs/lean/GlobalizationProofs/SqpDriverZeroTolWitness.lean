import GlobalizationProofs.SqpDriverSr2Model
import GlobalizationProofs.SqpDriverP5Count

/-!
# The SQP driver transition model: the 1-D tolerance-zero convergent witness (pin 907091f84)

Status: **witness added 2026-12-18; REVIEWED 2026-12-18 (by check)** (PROCESS rule 2). The theorems it applies keep
their own status: `sr2_unbounded` and `sr2_h_tendsto` are REVIEWED 2026-12-17 for their
statements; `extract_prefix`, `regime5_fStretch_count` and `regime5_combined_count` are
REVIEWED 2026-12-18 (the latter two strengthened 2026-12-18 at `d10467ea2`, REVIEWED 2026-12-18;
the three strengthened again 2026-12-18, the exported stays and stretch ends, REVIEWED 2026-12-18 by check,
rider of the 2026-12-18 witness review). The riders of the two-variable witness review applied
here (the equality-basis paragraph and the unexercised items dated 2026-12-18): REVIEWED
2026-12-18. No statement is changed here. Code pin `907091f84`; scope: both
experimental radius keys off. Notes: `proofs/lean/notes/sqp-driver-p3p5-statements.md` §2.11 (P4
witness 5), §3.12, §3.13.

**The problem.** One variable, ONE equality row: `f(x) = x`, `c(x) = x + x²`,
`h = |c(x)|` (EV-4), every evaluation at its own point (`zO.ev`). At the limit `x* = 0`: `c'(0) = 1`
(LICQ) and, with `L = f + λc`, `λ* = -1`.

**The configuration** `zCfg`: `cmCfg` (the shipped funnel constants `cmK`, `Δmin = 1/100`,
`Δinit = 1`, `Δmax = 10`) at TOLERANCE ZERO: `qpFeasTol = optTol = feasTol = 0`. Valid
(`z_valid`), `Δinit < ⊤`. Start `x₀ = 1/4` (`f = 1/4`, `h = 5/16`), `Δ = 1`. The zero-step test
then reads an exact zero step and the convergence test an exact KKT point; floating-point
arithmetic is outside the model (in IEEE double the iterates underflow after about ten majors:
`x_k` is squared at every major).

**The QP readings (exact arithmetic): the step is the QP's own; the multiplier is a definition**
(wording aligned 2026-12-18 with the two-variable witness's header). At `x_k` the linearised row
`(x_k + x_k²) + (1 + 2x_k)·p = 0` has exactly one solution, `p_k = -(x_k + x_k²)/(1 + 2x_k)`
(`zStep`): the QP's feasible set is `{p_k}` whatever its objective, so the answer is `optimal` with
that step. `|p_k| ≤ x_k ≤ 1/4 < Δ = 1`, so `regionLimited = false`. `p_k ≠ 0` and
`qpFeasTol = 0`, so the zero-step test fails (`z_notZero`). The commit's growth test needs a
binding step (`GrowsP`), so the radius stays `1`. The new iterate is
`x_{k+1} = x_k + p_k = x_k²/(1 + 2x_k)` (`zStep_add`): `0 < x_{k+1} ≤ x_k/2` (`zX_bd`,
`zX_succ_le`), so `x_k → 0` and no iterate is `0`. The multiplier `zLam` is a DEFINITION, not a proved KKT
row: `λ_{k+1} = -(1 + 2λ_k p_k)/(1 + 2x_k)`, `λ_0 = 0`, which is the QP's KKT row
`1 + H p + λ'(1 + 2x) = 0`, with the exact Lagrangian Hessian `H = λ c'' = 2λ` at the multiplier
the state holds, solved for `λ'` (ARGUED by that reading, not proved in Lean); about the definition,
`λ_k ∈ [-1, 0)` for `k ≥ 1` (`zLam_mem`) and `λ_k → -1` (`zLam_tendsto`). The recorded
`pred_k = -(g p + ½ H p²) = -p_k - λ_k p_k²` (`zPred`), so `|p_k| ≤ pred_k ≤ |p_k| + p_k²`
(`zPred_bd`).

**The acceptances are f-type** (`z_judge`): the trial passes the ceiling (`h_{k+1} ≤ 5/16 ≤ 100`),
the switching test (`0.999·h_k² ≤ |p_k| ≤ pred_k`, since `0.999·x(1 + x)(1 + 2x) ≤ 15/32` for
`x ≤ 1/4`) and Armijo (`σA·pred_k ≤ 2σA·|p_k| ≤ |p_k| = f_k - f_{k+1}`). Every major is
`ACCEPT/F·COMMIT` (`z_major`); `τ` stays `100`; no growth, no floor, no rejects, no restores.

**The driver readings.** `kf = true`, `qf = true` (all values finite), no B2, no elastic route
(the QP is optimal), no stop, no limit flag, no polish, no SOC (off). `converged = false`: at
tolerance zero the convergence test needs `h ≤ 0`, and `h_k = x_k + x_k² > 0` (`z_h_pos`), so no
iterate is an exact KKT point. `within = false` for the same reason (`h_k > feasTol = 0`).
`resid` (read by no branch: no watch is armed) records `max(|1 + λ_k(1 + 2x_k)|, h_k)`.

**The equality basis is recorded OFF (2026-12-18, rider of the two-variable witness review).**
The run records `eqb = false` in every state and `eqbB = false`, `eqbRung = none`,
`eqbOn = false`, `eqbZ = false` in every answer (`cmA0`), and EQ-9 is read with `on = id`
(`z_eqb`). At the release the default is ON: `equality_basis = true`
(`include/hven/sqp/sqp_options.h:398`) and the solve start sets
`st.eqb.on = opts_.advanced.equality_basis && seam.me() > 0` (S:6302), so with `me = 1` the shipped
solve starts with the basis on. All four `EqbConform` clauses therefore hold vacuously here:
`rebuild` and `rung` through the recorded `false`/`none`, `view` and `handOff` through the zero
step not firing (and `eqbOn = false`). The effect on this run is nil: the one row is independent
(`c'(x) = 1 + 2x ≠ 0` on the run), so the basis drops nothing and every QP is the one the
basis-off solve builds (a split that drops nothing leaves every QP byte-identical to off,
`sqp_options.h:394`).

**What is applied.**
* P4 (`p4_zero_tol`): `sr2_unbounded` and `sr2_h_tendsto` on the budget-lifted run (`K₀ = 0`,
  `on = id`; major `k` carries `maxIter = k + 1`, the idealization `UMajorRef`). Every hypothesis
  is proved: `UMajorRef` (`z_run`), `RegimeU` (`z_reg`: no B2 answer, no zero-step commit, no
  armed commit), EQ-9 (`z_eqb`), `Init`, `HNN`, `PK`, RS-22, `0 < σA`, `f` bounded below
  (`z_fbdd`). QP-14 is no longer a hypothesis (dropped as unused at the bounds re-pin,
  2026-12-18); `z_qp14` still proves it of the oracles. The run is a GENUINE CONVERGENT
  instance: infinite (`z_infinite`), `x_k → 0` (`zX_tendsto`), `h_k → 0` along the whole run
  (`z_h_tendsto`).
* P5'a (`p5_zero_tol_prefix`, `p5_zero_tol_nonvacuous`): `extract_prefix` on the first `N`
  majors at the fixed budget `maxIter = N` (`K₀ = 1`, `N ≥ 1`, so `hKN` holds), with QP-15
  (`z_qp15`: an optimal answer carries its step) and `Regime5` (`z_reg5`). For `N ≥ 2` the
  extraction reaches the last state (`ι M = N`), `M ≥ 1`, and every extracted step is f-type.
  `z_trialConform`: the explicit map `zT` conforms with `ι j = j + 1`; at the one tried radius
  (`Δ = 1`) its trial and `pred` are the QP's own answers.
* P5'b (`p5b_zero_tol`): `regime5_fStretch_count` and `regime5_combined_count` instantiate on the
  same prefix; their per-stretch counts are VACUOUS here. Since their correction of 2026-12-18
  they export `proj (seq (ι M)) = proj (seq N)`; `p5b_zero_tol_reach` (added and REVIEWED
  2026-12-18, with that correction) reads `ι M = N` and `1 ≤ M` (`N ≥ 2`) from their statements
  alone.

**LABEL (P5's criticality conclusions).** Criticality measure identically zero here
(`n = m = 1`, `c' ≠ 0`): the tangent space of the one row is `{0}`, so `χ ≡ 0`, and `zT.crit = 0`.
Every count with a premise `0 < ε ≤ χ` holds vacuously; the witness is non-vacuity for the
extraction only, NOT evidence that the criticality conclusions have content on a convergent run.

**The trial map at untried radii.** `TrialConformN` fixes `zT` only at the tried radius `Δ = 1`.
`zT` is extended constantly in the radius; that is NOT the QP map at every radius (at a radius
`< |p_k|` the QP's feasible set `{p_k}` is cut off). No P5 conclusion used here reads `zT` at an
untried radius except the vacuous counts.

**NOT exercised** (rule 5): the h-type arm (every accept is f-type; `h_coh` is not exercised);
a rejected rung (so `JudgedFin` and the ungated ladder are exercised only with `m = 0`, and
`p5_reject` only vacuously); a resume, a stay, an undo, the restoration cap, the radius floor and
growth; the warm keys, B2, SOC, slack reset, failure steps; the criticality content (`χ ≡ 0`).
Added 2026-12-18 (rider of the two-variable witness review): inequality rows and bounds
(`mi = 0`, no box, so complementarity and the dual sign are never non-trivial); the equality basis
ON, and the Z0 hand-off (the basis is recorded off, above); the watchdog; scaling.

MODEL statements. Tolerance gaps (PROCESS rule 7): ℝ width (FP-11), ℝ `h` (FP-9), exact ℝ
arithmetic (the readings are the QP's own in exact arithmetic only); `FunnelStrategy` only;
production build only. The budget lift is an IDEALIZATION: no shipped solve is an infinite run.
-/

namespace GlobalizationProofs

namespace SqpDriver

noncomputable section

open Classical Filter Topology

section ZeroTol

/-! ## 1. The problem, the iterates, the multipliers -/

/-- The QP step at `x`: the one solution of the linearised row `(x + x²) + (1 + 2x)·p = 0`. -/
def zStep (x : ℝ) : ℝ := -(x + x ^ 2) / (1 + 2 * x)

/-- The iterates: `x₀ = 1/4`, `x_{k+1} = x_k + p_k`. -/
def zX : ℕ → ℝ
  | 0 => 1 / 4
  | k + 1 => zX k + zStep (zX k)

/-- The multiplier the state holds at major `k`: `λ₀ = 0`; the QP of major `k` returns
`λ_{k+1} = -(1 + 2λ_k p_k)/(1 + 2x_k)` (its KKT row with `H = λ_k c'' = 2λ_k`). -/
def zLam : ℕ → ℝ
  | 0 => 0
  | k + 1 => -(1 + 2 * zLam k * zStep (zX k)) / (1 + 2 * zX k)

/-- The QP's own predicted decrease at major `k`: `-(g p + ½ H p²)`, `g = f' = 1`, `H = 2λ_k`. -/
def zPred (k : ℕ) : ℝ := -zStep (zX k) - zLam k * zStep (zX k) ^ 2

theorem zStep_add {x : ℝ} (hx : 0 < x) : x + zStep x = x ^ 2 / (1 + 2 * x) := by
  have hd : (1 + 2 * x) ≠ 0 := by linarith
  unfold zStep
  field_simp
  ring

/-- `-p = (x + x²)/(1 + 2x)` lies in `(0, x]`. -/
theorem zStep_bd {x : ℝ} (hx : 0 < x) : 0 < -zStep x ∧ -zStep x ≤ x := by
  have hd : 0 < 1 + 2 * x := by linarith
  have he : -zStep x = (x + x ^ 2) / (1 + 2 * x) := by unfold zStep; ring
  rw [he]
  refine ⟨by positivity, ?_⟩
  rw [div_le_iff₀ hd]
  nlinarith

/-- **The iterate invariant**: `0 < x_k ≤ 1/4`. -/
theorem zX_bd : ∀ k, 0 < zX k ∧ zX k ≤ 1 / 4
  | 0 => by norm_num [zX]
  | k + 1 => by
    obtain ⟨h0, h1⟩ := zX_bd k
    show 0 < zX k + zStep (zX k) ∧ zX k + zStep (zX k) ≤ 1 / 4
    rw [zStep_add h0]
    have hd : 0 < 1 + 2 * zX k := by linarith
    refine ⟨by positivity, ?_⟩
    rw [div_le_iff₀ hd]
    nlinarith

/-- **Halving**: `x_{k+1} ≤ x_k / 2`. -/
theorem zX_succ_le (k : ℕ) : zX (k + 1) ≤ zX k / 2 := by
  obtain ⟨h0, h1⟩ := zX_bd k
  show zX k + zStep (zX k) ≤ zX k / 2
  rw [zStep_add h0, div_le_iff₀ (by linarith)]
  nlinarith

theorem zX_succ_lt (k : ℕ) : zX (k + 1) < zX k := by
  have := zX_succ_le k; have := (zX_bd k).1; linarith

theorem zX_strictAnti : StrictAnti zX := strictAnti_nat_of_succ_lt zX_succ_lt

theorem zX_le_geom : ∀ k : ℕ, zX k ≤ 1 / 4 * (1 / 2) ^ k
  | 0 => by norm_num [zX]
  | k + 1 => by
    have := zX_succ_le k; have := zX_le_geom k
    rw [pow_succ]; linarith

/-- **`x_k → 0`** (honesty check: the run converges to the point `x* = 0`). -/
theorem zX_tendsto : Tendsto zX atTop (𝓝 0) := by
  have hg : Tendsto (fun k : ℕ => 1 / 4 * (1 / 2 : ℝ) ^ k) atTop (𝓝 0) := by
    have := (tendsto_pow_atTop_nhds_zero_of_lt_one (r := (1 / 2 : ℝ)) (by norm_num)
      (by norm_num)).const_mul (1 / 4)
    simpa using this
  exact tendsto_of_tendsto_of_tendsto_of_le_of_le tendsto_const_nhds hg
    (fun k => (zX_bd k).1.le) zX_le_geom

/-- The multiplier invariant: `λ_k ∈ [-1, 0]` (with `λ₀ = 0`). -/
theorem zLam_bd : ∀ k, -1 ≤ zLam k ∧ zLam k ≤ 0
  | 0 => by norm_num [zLam]
  | k + 1 => by
    obtain ⟨l0, l1⟩ := zLam_bd k
    obtain ⟨x0, -⟩ := zX_bd k
    obtain ⟨p0, p1⟩ := zStep_bd x0
    have hd : 0 < 1 + 2 * zX k := by linarith
    show -1 ≤ -(1 + 2 * zLam k * zStep (zX k)) / (1 + 2 * zX k) ∧
      -(1 + 2 * zLam k * zStep (zX k)) / (1 + 2 * zX k) ≤ 0
    refine ⟨?_, ?_⟩
    · rw [le_div_iff₀ hd]; nlinarith
    · rw [div_le_iff₀ hd]; nlinarith

/-- **The price invariant**: `λ_k ∈ [-1, 0)` for every multiplier the QP returns. -/
theorem zLam_mem (k : ℕ) : -1 ≤ zLam (k + 1) ∧ zLam (k + 1) < 0 := by
  obtain ⟨l0, l1⟩ := zLam_bd k
  obtain ⟨x0, -⟩ := zX_bd k
  obtain ⟨p0, -⟩ := zStep_bd x0
  have hd : 0 < 1 + 2 * zX k := by linarith
  refine ⟨(zLam_bd (k + 1)).1, ?_⟩
  show -(1 + 2 * zLam k * zStep (zX k)) / (1 + 2 * zX k) < 0
  rw [div_lt_iff₀ hd]; nlinarith

/-- `0 ≤ λ_{k+1} + 1 ≤ 2 x_k`. -/
theorem zLam_succ_add_one (k : ℕ) : 0 ≤ zLam (k + 1) + 1 ∧ zLam (k + 1) + 1 ≤ 2 * zX k := by
  obtain ⟨l0, l1⟩ := zLam_bd k
  obtain ⟨x0, -⟩ := zX_bd k
  obtain ⟨p0, p1⟩ := zStep_bd x0
  have hd : 0 < 1 + 2 * zX k := by linarith
  refine ⟨by linarith [(zLam_mem k).1], ?_⟩
  have : zLam (k + 1) ≤ 2 * zX k - 1 := by
    show -(1 + 2 * zLam k * zStep (zX k)) / (1 + 2 * zX k) ≤ 2 * zX k - 1
    rw [div_le_iff₀ hd]; nlinarith
  linarith

/-- **`λ_k → -1 = λ*`** (honesty check: the multiplier at the limit, where `c'(0) = 1`). -/
theorem zLam_tendsto : Tendsto zLam atTop (𝓝 (-1)) := by
  have h1 : Tendsto (fun k => zLam (k + 1) + 1) atTop (𝓝 0) := by
    have h2 : Tendsto (fun k => 2 * zX k) atTop (𝓝 0) := by simpa using zX_tendsto.const_mul 2
    exact tendsto_of_tendsto_of_tendsto_of_le_of_le tendsto_const_nhds h2
      (fun k => (zLam_succ_add_one k).1) (fun k => (zLam_succ_add_one k).2)
  have h3 : Tendsto (fun k => zLam (k + 1)) atTop (𝓝 (-1)) := by
    have := h1.add_const (-1); simpa using this
  exact (tendsto_add_atTop_iff_nat 1).mp h3

/-- `|p_k| ≤ pred_k ≤ |p_k| + p_k²`. -/
theorem zPred_bd (k : ℕ) : -zStep (zX k) ≤ zPred k ∧ zPred k ≤ -zStep (zX k) + zStep (zX k) ^ 2 := by
  obtain ⟨l0, l1⟩ := zLam_bd k
  have hp : 0 ≤ zStep (zX k) ^ 2 := sq_nonneg _
  unfold zPred
  constructor <;> nlinarith

/-- The violation `h = x + x²` is positive at every iterate. -/
theorem z_h_pos (k : ℕ) : 0 < zX k + zX k ^ 2 := by have := (zX_bd k).1; positivity

/-- The step lies strictly inside the radius `Δ = 1` (the support of the recorded
`regionLimited = false`). -/
theorem z_step_inside (k : ℕ) : |zStep (zX k)| < 1 := by
  obtain ⟨x0, x1⟩ := zX_bd k
  obtain ⟨p0, p1⟩ := zStep_bd x0
  rw [abs_of_neg (by linarith)]
  linarith

/-- No iterate is feasible, so none is an exact KKT point (the support of the recorded
`converged = false` and `within = false` at `feasTol = 0`). -/
theorem z_not_feasible (k : ℕ) : ¬ zX k + zX k ^ 2 ≤ 0 := not_le.mpr (z_h_pos k)

/-! ## 2. The driver objects -/

/-- The evaluation: `f(x) = x`, ONE equality row `c(x) = x + x²`, `h = |c(x)|` (EV-4), finite. -/
def zEval (x : Vec cmSig.n) : Vals cmSig :=
  ⟨rv (coord x), rv |coord x + coord x ^ 2|, true, ()⟩

/-- The configuration at TOLERANCE ZERO: `cmCfg` with `qpFeasTol = optTol = feasTol = 0`
(`Δinit = 1`). -/
def zCfg : Cfg := { cmCfg with feasTol := 0, optTol := 0, qpFeasTol := 0 }

/-- The configuration at the budget `maxIter = M`. -/
def zCM (M : ℕ) : Cfg := { zCfg with maxIter := M }

/-- The oracles: `rfO` (RS-22 on `Sub`), with QP-15 added to `Qp` and `Lad`, and `Ev` the
evaluation of this problem. -/
def zO : Oracles cmSig :=
  { rfO with qp := fun i q => cmO.qp i q ∧ (q.status = .optimal → q.p.isSome = true)
             lad := fun i q r => cmO.lad i q r ∧ (r.usable = true → r.proj.p.isSome = true)
             ev := fun _ x v => v = zEval x }

/-- Major `k`'s QP answer: optimal, the step `p_k`, NOT region-limited (`|p_k| < 1`), the QP's
own `pred_k` and multiplier `λ_{k+1}`. -/
def zQs (k : ℕ) : QpOut cmSig :=
  { cmQsOpt (zStep (zX k)) with regionLimited := false, pred := rv (zPred k),
                                lamE := fun _ => zLam (k + 1) }

/-- Major `k`'s answers. -/
def zA (k : ℕ) : Ans cmSig :=
  { cmA0 with resid := rv (max |1 + zLam k * (1 + 2 * zX k)| (zX k + zX k ^ 2)),
              qs := zQs k, evF1 := zEval (pt (zX (k + 1))), evT := zEval (pt (zX (k + 1))),
              evC := zEval (pt (zX (k + 1))), lamC := (fun _ => zLam (k + 1), 0),
              predT := rv (zPred k), predF1 := rv (zPred k), predFl := rv (zPred k) }

/-- The initial state: `x = 1/4`, `f = 1/4`, `h = 5/16`, `Δ = 1`, `λ = 0`. -/
def zS0 : DState cmSig := { cmS0 with x := pt (1 / 4), ev := zEval (pt (1 / 4)) }

/-- The run: major `k` commits the QP step from `zS k` (the `accept` constructor's writes). The
writes read no iteration budget, so the base configuration stands for every `zCM M`. -/
def zS : ℕ → DState cmSig
  | 0 => zS0
  | k + 1 =>
    commitState zCfg (optS zCfg (zS k) (zA k)) (zA k)
      ((optS zCfg (zS k) (zA k)).x + pt (zStep (zX k)))
      (if (vOut zCfg (zS k) (zA k)).socApplied then (zA k).socA.seed else (qsE (zA k)).seed)
      false (qsE (zA k)).regionLimited (vOut zCfg (zS k) (zA k)).ctx
      (decide ((vOut zCfg (zS k) (zA k)).v = .acceptH)) (vOut zCfg (zS k) (zA k)).F

theorem z_qsE (k : ℕ) : qsE (zA k) = zQs k := by simp [qsE, zA, cmA0]

theorem zEval_h (r : ℝ) (hr : 0 < r) : (zEval (pt r)).h = rv (r + r ^ 2) := by
  simp only [zEval, coord_pt]
  rw [abs_of_pos (by positivity)]

/-- **The zero-step test fails at tolerance zero**: the step is nonzero. -/
theorem z_notZero (cfg : Cfg) (hq : cfg.qpFeasTol = 0) (k : ℕ) : ¬ ZeroStep cfg (qsE (zA k)) := by
  rintro ⟨-, v, hv, hle⟩
  rw [z_qsE] at hv
  simp only [zQs, cmQsOpt, Option.some.injEq] at hv
  subst hv
  rw [norm_pt, hq, zero_mul] at hle
  have := (zStep_bd (zX_bd k).1).1
  have h0 : |zStep (zX k)| = 0 := le_antisymm hle (abs_nonneg _)
  rw [abs_eq_zero] at h0
  linarith

/-- `judge` on a finite context, not in full-step mode, with the ceiling, switching and Armijo
passed: `acceptF` with the width kept (FC:86-90). -/
theorem judge_acceptF {K : FunnelK} {F : FunnelSt} {c : JCtx} {fo fn ho hn p : ℝ}
    (hfo : c.fOld.fin = some fo) (hfn : c.fNew.fin = some fn) (hho : c.hOld.fin = some ho)
    (hhn : c.hNew.fin = some hn) (hp : c.pred.fin = some p) (hfull : F.full = false)
    (h1 : hn ≤ F.τ) (h2 : K.δ * ho * ho ≤ p) (h3 : K.σA * p ≤ fo - fn) :
    judge K F c = (.acceptF, .none, { F with τLast := F.τ, judged := true }) := by
  unfold judge
  rw [hfo, hfn, hho, hhn, hp]
  simp only [hfull, Bool.false_eq_true, ite_false, h1, not_true, h2, h3, ite_true]

/-! ## 3. The run, by an invariant -/

/-- The fields of the run's state at major `k` that the next major reads. -/
def ZInv (k : ℕ) (s : DState cmSig) : Prop :=
  s.x = pt (zX k) ∧ s.ev = zEval (pt (zX k)) ∧ s.fs = none ∧ s.iter = k ∧ s.spentResto = 0 ∧
    s.latch = ⟨false, false, false⟩ ∧ s.funnel.full = false ∧ s.Δ = ((1 : ℝ) : Radius) ∧
    s.eqb = false ∧ s.lamE = (fun _ => zLam k)

/-- The post-prelude state at major `k`: `ZInv`, started, the width `τ = 100`. -/
def ZPre (k : ℕ) (Q : DState cmSig) : Prop :=
  ZInv k Q ∧ Q.started = true ∧ Q.funnel.τ = 100 ∧ Q.funnel.init = true

theorem z_inv0 : ZInv 0 (zS 0) := ⟨rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl⟩

theorem z_pre0 (cfg : Cfg) (hK : cfg.K = cmK) (hw : cfg.warmIngest = false) :
    ZPre 0 (preludeState cfg (zS 0) (zA 0)) := by
  have hseed : seedState cfg (zS 0) =
      { zS0 with funnel := ⟨100, 100, false, true, false⟩, started := true } := by
    have hr : FunnelSt.reset cfg.K (zS0.ev.h.toR) zS0.funnel = ⟨100, 100, false, true, false⟩ := by
      have hh : zS0.ev.h = rv (1 / 4 + (1 / 4) ^ 2) := zEval_h _ (by norm_num)
      rw [hK, hh, rv_toR]
      simp only [FunnelSt.reset, cmK, zS0, cmS0]
      norm_num
    unfold seedState
    simp only [show (zS 0).started = false from rfl, Bool.false_eq_true, ite_false, hw]
    show { zS0 with funnel := FunnelSt.reset cfg.K (zS0.ev.h.toR) zS0.funnel, started := true } = _
    rw [hr]
  have hpre : preludeState cfg (zS 0) (zA 0) =
      { zS0 with funnel := ⟨100, 100, false, true, false⟩, started := true } := by
    unfold preludeState
    simp only
    rw [hseed, watchState_none _ rfl]
    rfl
  rw [hpre]
  exact ⟨⟨rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl⟩, rfl, rfl, rfl⟩

theorem z_pre_succ (cfg : Cfg) (k : ℕ) (hI : ZPre (k + 1) (zS (k + 1))) :
    ZPre (k + 1) (preludeState cfg (zS (k + 1)) (zA (k + 1))) := by
  rw [prelude_id_of cfg _ _ hI.2.1 hI.1.2.2.1 rfl]; exact hI

/-- The post-optimal state keeps the post-prelude fields (no B2). -/
theorem z_optS (cfg : Cfg) (k : ℕ) :
    (optS cfg (zS k) (zA k)).x = (preludeState cfg (zS k) (zA k)).x ∧
    (optS cfg (zS k) (zA k)).ev = (preludeState cfg (zS k) (zA k)).ev ∧
    (optS cfg (zS k) (zA k)).funnel = (preludeState cfg (zS k) (zA k)).funnel ∧
    (optS cfg (zS k) (zA k)).fs = (preludeState cfg (zS k) (zA k)).fs ∧
    (optS cfg (zS k) (zA k)).latch = (preludeState cfg (zS k) (zA k)).latch ∧
    (optS cfg (zS k) (zA k)).iter = (preludeState cfg (zS k) (zA k)).iter ∧
    (optS cfg (zS k) (zA k)).spentResto = (preludeState cfg (zS k) (zA k)).spentResto ∧
    (optS cfg (zS k) (zA k)).started = (preludeState cfg (zS k) (zA k)).started ∧
    (optS cfg (zS k) (zA k)).Δ = (preludeState cfg (zS k) (zA k)).Δ ∧
    (dispS cfg (zS k) (zA k)).x = (preludeState cfg (zS k) (zA k)).x ∧
    ((preludeState cfg (zS k) (zA k)).eqb = false → (optS cfg (zS k) (zA k)).eqb = false) := by
  obtain ⟨h1, h2, h3, h4, h5, h6, h7, h8, h9⟩ :=
    build_fields (a := zA k) rfl (preludeState cfg (zS k) (zA k))
  simp only [optS, optState, dispS, preDispS, dispatchState, qpState]
  refine ⟨h1, h2, h3, h4, h5, h6, h7, h8, h9, h1, fun he => ?_⟩
  unfold buildState
  simp only [show (zA k).b2 = none from rfl]
  split_ifs
  · rfl
  · exact he

/-- **Major `k`'s judge: an f-type acceptance, the width kept.** -/
theorem z_judge (cfg : Cfg) (hK : cfg.K = cmK) (k : ℕ)
    (hP : ZPre k (preludeState cfg (zS k) (zA k))) :
    judge cfg.K (optS cfg (zS k) (zA k)).funnel
        (mainCtx (preludeState cfg (zS k) (zA k)) (optS cfg (zS k) (zA k)) (zA k)) =
      (.acceptF, .none, { (optS cfg (zS k) (zA k)).funnel with
          τLast := (optS cfg (zS k) (zA k)).funnel.τ, judged := true }) := by
  obtain ⟨⟨-, hev, -, -, -, -, hfull, -⟩, -, hτ, -⟩ := hP
  obtain ⟨-, hE, hF, -⟩ := z_optS cfg k
  obtain ⟨x0, x1⟩ := zX_bd k
  obtain ⟨y0, y1⟩ := zX_bd (k + 1)
  obtain ⟨p0, p1⟩ := zStep_bd x0
  obtain ⟨q0, q1⟩ := zPred_bd k
  have hxs : zX (k + 1) = zX k + zStep (zX k) := rfl
  rw [hK]
  refine judge_acceptF (fo := zX k) (fn := zX (k + 1)) (ho := zX k + zX k ^ 2)
    (hn := zX (k + 1) + zX (k + 1) ^ 2) (p := zPred k) ?_ ?_ ?_ ?_ ?_ ?_ ?_ ?_ ?_
  · show (optS cfg (zS k) (zA k)).ev.f.fin = _; rw [hE, hev]; exact rv_fin _
  · exact rv_fin _
  · show (preludeState cfg (zS k) (zA k)).ev.h.fin = _; rw [hev, zEval_h _ x0]; exact rv_fin _
  · show (zEval (pt (zX (k + 1)))).h.fin = _; rw [zEval_h _ y0]; exact rv_fin _
  · exact rv_fin _
  · rw [hF]; exact hfull
  · rw [hF, hτ]; nlinarith
  · -- switching: `0.999·h_k² ≤ |p_k| ≤ pred_k`
    show 999 / 1000 * (zX k + zX k ^ 2) * (zX k + zX k ^ 2) ≤ zPred k
    have hd : 0 < 1 + 2 * zX k := by linarith
    have he : -zStep (zX k) = (zX k + zX k ^ 2) / (1 + 2 * zX k) := by unfold zStep; ring
    have hq : 0 < zX k + zX k ^ 2 := z_h_pos k
    have hqd : (zX k + zX k ^ 2) * (1 + 2 * zX k) ≤ 15 / 32 := by nlinarith
    have hsw : 999 / 1000 * (zX k + zX k ^ 2) * (zX k + zX k ^ 2) ≤ -zStep (zX k) := by
      rw [he, le_div_iff₀ hd]
      nlinarith
    linarith
  · -- Armijo: `σA·pred_k ≤ 2σA·|p_k| ≤ |p_k| = f_k - f_{k+1}`
    show 1 / 10000 * zPred k ≤ zX k - zX (k + 1)
    rw [hxs]
    nlinarith

/-- After major `k` the next state is the next iterate, the width kept. -/
theorem z_next (k : ℕ) (hP : ZPre k (preludeState zCfg (zS k) (zA k))) :
    ZPre (k + 1) (zS (k + 1)) := by
  have hJ := z_judge zCfg rfl k hP
  obtain ⟨⟨hx, hev, hfs, hit, hsp, hlat, hfull, hΔ, heqb, -⟩, hst, hτ, hinit⟩ := hP
  obtain ⟨ox, oev, oF, ofs, olat, oit, osp, ost, oΔ, -, oeqb⟩ := z_optS zCfg k
  obtain ⟨-, -, h3, -⟩ := vOut_plain (cfg := zCfg) (s := zS k) (a := zA k) rfl rfl
    (z_notZero _ rfl k) rfl
  rw [hJ] at h3
  have hng : ¬ GrowsP zCfg.growth false (qsE (zA k)).regionLimited
      (optS zCfg (zS k) (zA k)).Δ (vOut zCfg (zS k) (zA k)).ctx.pred
      (Rd.sub (optS zCfg (zS k) (zA k)).ev.f (vOut zCfg (zS k) (zA k)).ctx.fNew)
      (decide ((vOut zCfg (zS k) (zA k)).v = .acceptH)) := fun hg => by
    have := hg.2.1; rw [z_qsE] at this; simp [zQs] at this
  rw [zS]
  refine ⟨⟨?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_⟩, ?_, ?_, ?_⟩ <;> simp only [commitState]
  · rw [ox, hx, pt_add]; rfl
  · rfl
  · rw [ofs, hfs]
  · rw [oit, hit]
  · rw [osp, hsp]
  · rw [olat, hlat]; rfl
  · rw [h3]; show (optS zCfg (zS k) (zA k)).funnel.full = false; rw [oF, hfull]
  · rw [ite_eq_right hng, oΔ, hΔ]
  · exact oeqb heqb
  · rfl
  · rw [ost, hst]
  · rw [h3]; show (optS zCfg (zS k) (zA k)).funnel.τ = 100; rw [oF, hτ]
  · rw [h3]; show (optS zCfg (zS k) (zA k)).funnel.init = true; rw [oF, hinit]

/-- The invariant at every state after the first major. -/
theorem z_inv_all : ∀ k, ZPre (k + 1) (zS (k + 1))
  | 0 => z_next 0 (z_pre0 zCfg rfl rfl)
  | k + 1 => z_next (k + 1) (z_pre_succ zCfg k (z_inv_all k))

/-- The post-prelude state at every major, for any configuration with the funnel constants and
no warm ingest. -/
theorem z_pre_all (cfg : Cfg) (hK : cfg.K = cmK) (hw : cfg.warmIngest = false) :
    ∀ k, ZPre k (preludeState cfg (zS k) (zA k))
  | 0 => z_pre0 cfg hK hw
  | k + 1 => z_pre_succ cfg k (z_inv_all k)

/-- The state at every major: `ZInv`. -/
theorem z_inv (k : ℕ) : ZInv k (zS k) := by
  rcases k with _ | k
  · exact z_inv0
  · exact (z_inv_all k).1

/-- The run's writes read no iteration budget: `zS (k + 1)` is the commit at `zCM M`. -/
theorem zS_succ_eq (M k : ℕ) : zS (k + 1) =
    commitState (zCM M) (optS (zCM M) (zS k) (zA k)) (zA k)
      ((optS (zCM M) (zS k) (zA k)).x + pt (zStep (zX k)))
      (if (vOut (zCM M) (zS k) (zA k)).socApplied then (zA k).socA.seed else (qsE (zA k)).seed)
      false (qsE (zA k)).regionLimited (vOut (zCM M) (zS k) (zA k)).ctx
      (decide ((vOut (zCM M) (zS k) (zA k)).v = .acceptH)) (vOut (zCM M) (zS k) (zA k)).F :=
  rfl

/-- **Major `k` at any budget `M > k`: `ACCEPT/F·COMMIT`.** -/
theorem z_major (M k : ℕ) (hk : k < M) :
    MajorAns (zCM M) zO (.accept .f .commit) (zS k) (.cont (zS (k + 1))) (zA k) := by
  have hP := z_pre_all (zCM M) rfl rfl k
  have hJ := z_judge (zCM M) rfl k hP
  obtain ⟨⟨hx, -, hfs, hit, hsp, hlat, -⟩, -⟩ := hP
  obtain ⟨-, -, -, ofs, olat, -, -, -, -, dx, -⟩ := z_optS (zCM M) k
  obtain ⟨h1, -, -, hsoc, hsr, hxT, -⟩ := vOut_plain (cfg := zCM M) (s := zS k) (a := zA k) rfl
    rfl (z_notZero _ rfl k) rfl
  rw [hJ] at h1
  have hok : AnsOk (zCM M) zO (zS k) (zA k) := by
    refine ⟨fun _ => trivial,
      fun _ => ⟨⟨by simp [zA, zQs, cmQsOpt], by simp [zA, zQs, cmQsOpt]⟩,
        by simp [zA, zQs, cmQsOpt]⟩,
      fun h => absurd h.2.1 (by simp [zA, cmA0]), fun h => absurd h.2.1 (by simp [zCM, zCfg, cmCfg]),
      fun _ v hv => ?_, fun h => absurd h.2.2.1 (by simp [zCM, zCfg, cmCfg]),
      bx8_of_isSome (by rw [z_qsE]; rfl)⟩
    rw [show (qsV (zCM M) (zS k) (zA k)).p = (qsE (zA k)).p from rfl, z_qsE] at hv
    simp only [zQs, cmQsOpt, Option.some.injEq] at hv
    subst hv
    show (zA k).evT = zEval ((dispS (zCM M) (zS k) (zA k)).x + pt (zStep (zX k)))
    rw [dx, hx, pt_add]; rfl
  have hPo : Popt (zCM M) (zS k) (zA k) := by
    refine ⟨⟨⟨ptest_of _ _ _ rfl rfl (by rw [hlat]) rfl rfl ?_, rfl, rfl, rfl⟩, Or.inl rfl,
      by rw [z_qsE]; rfl⟩, fun h => z_notZero _ rfl k h.1⟩
    rw [hit, hsp]; show k + 0 < M; omega
  have hC0 : ¬ C0 (optS (zCM M) (zS k) (zA k)) (zA k) := by
    rw [C0, olat, hlat]
    rintro (h | h)
    · simp [pushLatch, zA, cmA0] at h
    · simp [zA, cmA0] at h
  refine majorAns_accept (xC := (optS (zCM M) (zS k) (zA k)).x + pt (zStep (zX k))) hok hPo
    (by rw [h1]; rfl) ?_ (by rw [ite_eq_right hC0]) ?_ ?_
  · rw [hxT, z_qsE]; rfl
  · have hfs' : ¬ ((optS (zCM M) (zS k) (zA k)).fs.isSome = true ∧
        (vOut (zCM M) (zS k) (zA k)).rc = .none) := fun h => by rw [ofs, hfs] at h; simp at h
    rw [acceptKind, hsoc, hsr, ite_eq_right (by simp), ite_eq_right (by simp),
      ite_eq_right (z_notZero _ rfl k), ite_eq_right hfs', h1]
    rfl
  · rw [ite_eq_right (by decide), zS_succ_eq M k]

/-- The run's answers conform (EV-4, EV-8). -/
theorem z_refConform (cfg : Cfg) (hsoc : cfg.soc = false) (hrole : cfg.role = .main) (k : ℕ) :
    RefConform cfg (zS k) (zA k) := by
  refine refConform_of hsoc hrole rfl (fun h => absurd h.2.2 (by rw [z_qsE]; simp [zQs, cmQsOpt]))
    ?_
  have he : ∀ r : ℝ, ∀ h, (zEval (pt r)).h.fin = some h → 0 ≤ h := fun r h hh => by
    simp only [zEval, coord_pt, rv_fin, Option.some.injEq] at hh
    rw [← hh]; exact abs_nonneg _
  rintro v (rfl | rfl | rfl | rfl | rfl | ⟨x, hx⟩) h hh
  · exact he _ h hh
  · exact he _ h hh
  · exact cmVals_hnn (f := 1) (r := 1) zero_le_one hh
  · exact cmVals_hnn (f := 1) (r := 1) zero_le_one hh
  · exact he _ h hh
  · simp [zA, cmA0] at hx

/-! ## 4. The common hypotheses -/

theorem z_valid (M : ℕ) : (zCM M).Valid :=
  ⟨by norm_num [zCM, zCfg, cmCfg], WithTop.coe_le_coe.mpr (by norm_num [zCM, zCfg, cmCfg]),
    WithTop.coe_le_coe.mpr (by norm_num [zCM, zCfg, cmCfg]),
    fun _ => WithTop.coe_le_coe.mpr (by norm_num [zCM, zCfg, cmCfg])⟩

theorem z_valid0 : zCfg.Valid :=
  ⟨by norm_num [zCfg, cmCfg], WithTop.coe_le_coe.mpr (by norm_num [zCfg, cmCfg]),
    WithTop.coe_le_coe.mpr (by norm_num [zCfg, cmCfg]),
    fun _ => WithTop.coe_le_coe.mpr (by norm_num [zCfg, cmCfg])⟩

/-- The configuration is at tolerance zero. -/
theorem z_tol : zCfg.qpFeasTol = 0 ∧ zCfg.optTol = 0 ∧ zCfg.feasTol = 0 := ⟨rfl, rfl, rfl⟩

theorem z_qp14 : QP_14 zO := ⟨fun _ _ h hp => h.1.2 hp, fun _ _ _ h hp => h.1.2.2 hp⟩

/-- QP-15: an optimal answer carries its step (by construction of `zO`; the QP's own answers
carry `p_k`). -/
theorem z_qp15 : QP_15 zO := ⟨fun _ _ h ho => h.2 ho, fun _ _ _ h hu => h.2 hu⟩

theorem z_rs22 : RS_22 zO := fun _ _ h => h.2

theorem z_init (M : ℕ) : Init (zCM M) (zS 0) :=
  ⟨rfl, Or.inl rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl⟩

theorem z_init0 : Init zCfg (zS 0) :=
  ⟨rfl, Or.inl rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl, rfl⟩

theorem z_hnn0 : HNN (zS 0) := by
  refine ⟨fun h hh => ?_, fun r hr => ?_, fun w hw => ?_⟩
  · simp only [zS, zS0, zEval, coord_pt, rv_fin, Option.some.injEq] at hh
    rw [← hh]; exact abs_nonneg _
  · cases hr
  · cases hw

/-- EQ-9 conformance with `on = id` (every basis is off). -/
theorem z_eqb (cfg : Cfg) (hq : cfg.qpFeasTol = 0) (k : ℕ) : EqbConform id cfg (zS k) (zA k) where
  rebuild _ h := absurd h (by show ¬ (false = true); decide)
  rung b h _ := by simp [zA, cmA0] at h
  view hz _ := absurd hz (z_notZero _ hq k)
  handOff h := absurd h.1 (z_notZero _ hq k)

/-- `RegimeU` (read without the budget) at every major: no B2 answer, no zero-step commit
(Rg-Z: the step is nonzero and the tolerance is zero), no commit with the mode armed. -/
theorem z_reg (cfg : Cfg) (hK : cfg.K = cmK) (hw : cfg.warmIngest = false) (k : ℕ) :
    RegimeU cfg (.accept .f .commit) (zS k) (zA k) := by
  refine ⟨fun h => by simp [zA, cmA0] at h, fun h => by simp [ExcAt] at h, fun h => ?_⟩
  have := h.2.1
  rw [(z_pre_all cfg hK hw k).1.2.2.1] at this
  cases this

/-- `f(x_k) = x_k > 0`: `f` is bounded below by `0`. -/
theorem z_fbdd : ∃ L, ∀ k, L ≤ (measV (zS k).ev).φ := by
  refine ⟨0, fun k => ?_⟩
  rw [(z_inv k).2.1]
  simp only [measV, zEval, coord_pt, rv_toR]
  exact (zX_bd k).1.le

/-- `h_k = x_k + x_k²` at every state of the run. -/
theorem z_theta (k : ℕ) : (measV (zS k).ev).θ = zX k + zX k ^ 2 := by
  rw [(z_inv k).2.1]
  simp only [measV, zEval, coord_pt, rv_toR]
  rw [abs_of_pos (z_h_pos k), max_eq_right (z_h_pos k).le]

/-! ## 5. P4: `sr2_unbounded` and `sr2_h_tendsto` on the budget-lifted run -/

/-- `hrun`: every major is a budget-lifted conforming major (`M = k + 1`). -/
theorem z_run : ∀ k, UMajorRef zCfg zO (.accept .f .commit) (zS k) (.cont (zS (k + 1))) (zA k) :=
  fun k => ⟨k + 1, z_major (k + 1) k (Nat.lt_succ_self k), z_refConform _ rfl rfl k⟩

/-- **The run is infinite**: every major continues (honesty check, not a hypothesis). -/
theorem z_infinite : ∀ k, Major (zCM (k + 1)) zO (.accept .f .commit) (zS k) (.cont (zS (k + 1))) :=
  fun k => (z_major (k + 1) k (Nat.lt_succ_self k)).major

/-- **`h_k → 0` along the whole run** (honesty check, computed directly). -/
theorem z_h_tendsto : Tendsto (fun k => (measV (zS k).ev).θ) atTop (𝓝 0) := by
  simp only [z_theta]
  have := zX_tendsto.add (zX_tendsto.pow 2)
  simpa using this

/-- **The tolerance-zero convergent witness, applied to P4** (rule 6, P4 witness 5; added
2026-12-18; REVIEWED 2026-12-18 by check): every hypothesis of `sr2_unbounded` and `sr2_h_tendsto` holds on the
budget-lifted run (`K₀ = 0`, `on = id`), and their conclusions follow. A GENUINE CONVERGENT
instance at tolerance zero: `x_k → 0` (`zX_tendsto`), LICQ at the limit, `λ_k → -1`
(`zLam_tendsto`), every QP reading the QP's own in exact arithmetic, every major
`ACCEPT/F·COMMIT`. The budget lift is the idealization `UMajorRef`. -/
theorem p4_zero_tol :
    (∃ (ι : ℕ → ℕ) (pr : ℕ → ℝ) (Rs : ℕ → Prop) (K₁ : ℕ), StrictMono ι ∧
      (∀ j ≥ K₁,
        RefStep (cmP.strategy cmP.klvUpdate) zCfg.K.σA
            (runLS (fun i => (proj (zS (ι i))).x) pr) (proj (zS (ι j))) (proj (zS (ι (j + 1)))) ∨
          (Rs j ∧ ResumeStep cmP zCfg.rrr (proj (zS (ι j))) (proj (zS (ι (j + 1)))))) ∧
      (∀ n, ((Finset.range n).filter Rs).card ≤ zCfg.maxEntries) ∧
      (∀ k, ∃ j, k ≤ ι j)) ∧
    (∃ ι : ℕ → ℕ, StrictMono ι ∧
      Tendsto (fun j => (measV (zS (ι j)).ev).θ) atTop (𝓝 0)) :=
  ⟨sr2_unbounded (K₀ := 0) z_valid0 (WithTop.coe_lt_top _) cm_PK z_rs22 id z_init0 z_hnn0
      z_run (z_eqb zCfg rfl) (fun k _ => z_reg zCfg rfl rfl k),
    sr2_h_tendsto (K₀ := 0) z_valid0 (WithTop.coe_lt_top _) cm_PK (by norm_num [zCfg, cmCfg, cmK])
      z_rs22 id z_init0 z_hnn0 z_run (z_eqb zCfg rfl) (fun k _ => z_reg zCfg rfl rfl k)
      z_fbdd⟩

/-! ## 6. P5'a: `extract_prefix` on a finite prefix (fixed budget `maxIter = N`) -/

/-- The leaf of every major. -/
def zLeaf : ℕ → Leaf := fun _ => .accept .f .commit

/-- The prefix's majors at the budget `N`. -/
theorem z_runN (N : ℕ) : ∀ k < N, MajorRef (zCM N) zO (zLeaf k) (zS k) (.cont (zS (k + 1))) (zA k) :=
  fun k hk => ⟨z_major N k hk, z_refConform _ rfl rfl k⟩

/-- No watchdog revert past the seed major. -/
theorem z_wd (M k : ℕ) (hk : 1 ≤ k) : ¬ WdRev (zCM M) (zS k) (zA k) := by
  obtain ⟨j, rfl⟩ : ∃ j, k = j + 1 := ⟨k - 1, by omega⟩
  exact noWd_of (z_inv_all j).2.1 (z_inv_all j).1.2.2.1

/-- `Regime5` at every major. -/
theorem z_reg5 (M k : ℕ) : Regime5 (zCM M) (zLeaf k) (zS k) (zA k) := by
  obtain ⟨-, -, -, hsoc, hsr, -⟩ := vOut_plain (cfg := zCM M) (s := zS k) (a := zA k) rfl rfl
    (z_notZero _ rfl k) rfl
  refine ⟨z_reg (zCM M) rfl rfl k, by simp [zLeaf, Leaf.label], by simp [zLeaf, Leaf.label],
    by simp [elasticApplied, zA, zQs, cmQsOpt, cmA0], hsoc, hsr,
    fun r => ⟨by simp [zLeaf], by simp [zLeaf]⟩, fun h => absurd h (by simp [zLeaf, Leaf.label])⟩

/-- **P5'a applied to the prefix of length `N`** (`K₀ = 1`, `1 ≤ N`; added and REVIEWED
2026-12-18 by check): every hypothesis of `extract_prefix` holds, including QP-15 (`z_qp15`) and
`hKN`, and its conclusion follows. Criticality measure identically zero here (`n = m = 1`,
`c' ≠ 0`). -/
theorem p5_zero_tol_prefix (N : ℕ) (hN : 1 ≤ N) :
    ∃ (M : ℕ) (ι : ℕ → ℕ), ι 0 = 1 ∧ ι M ≤ N ∧ (∀ j < M, ι j < ι (j + 1)) ∧
      proj (zS (ι M)) = proj (zS N) ∧ (∃ T, TrialConformN (zCM N) zS zLeaf zA ι M T) ∧
      ∀ T : TrialMap cmSig, TrialConformN (zCM N) zS zLeaf zA ι M T →
      ∃ R : CritPrefix cmP (zCM N).K.σA T.toCrit M,
        (∀ j ≤ M, R.seq j = ⟨(j, (proj (zS (ι j))).x), (proj (zS (ι j))).s⟩) ∧
        (∀ j < M, (R.kind j = .fStep ↔ endLeaf zLeaf ι j = .accept .f .commit) ∧
          (R.kind j = .hStep ↔ endLeaf zLeaf ι j = .accept .h .commit) ∧
          (R.kind j = .restore ↔ (endLeaf zLeaf ι j).resumes = true)) ∧
        (∀ j < M, (zCM N).Δmin ≤ R.Δstart j) ∧
        (∀ j < M, ∃ m, R.Δ j = R.Δstart j * (1 / 2) ^ m ∧ ∀ i < m,
          ¬ Acceptable (cmP.strategy cmP.klvUpdate) (zCM N).K.σA T.toCrit.toLS (R.seq j)
            (R.Δstart j * (1 / 2) ^ i)) ∧
        (∀ j, j + 1 < M → R.kind j ≠ .restore → R.Δ j ≤ R.Δstart (j + 1)) ∧
        ((Finset.range M).filter (fun j => R.kind j = .restore)).card ≤ (zCM N).maxEntries := by
  obtain ⟨M, ι, h1, h2, h3, h4, -, h5, h6⟩ :=
    extract_prefix (z_valid N) (WithTop.coe_lt_top _) cm_PK z_rs22 z_qp15 (z_init N) z_hnn0
      (z_runN N) le_rfl hN (fun k hk _ => z_wd N k hk) (fun k _ _ => z_reg5 N k)
  exact ⟨M, ι, h1, h2, h3, h4, h5, h6⟩

/-- **Non-vacuity of `extract_prefix`** (`N ≥ 2`): the extraction reaches the last state
(`ι M = N`), has at least one step (`1 ≤ M`), and for the conforming map it supplies there is a
`CritPrefix` whose every step is f-type. Criticality measure identically zero here
(`n = m = 1`, `c' ≠ 0`). -/
theorem p5_zero_tol_nonvacuous (N : ℕ) (hN : 2 ≤ N) :
    ∃ (M : ℕ) (ι : ℕ → ℕ) (T : TrialMap cmSig), 1 ≤ M ∧ ι 0 = 1 ∧ ι M = N ∧
      TrialConformN (zCM N) zS zLeaf zA ι M T ∧
      ∃ R : CritPrefix cmP (zCM N).K.σA T.toCrit M, ∀ j < M, R.kind j = .fStep := by
  obtain ⟨M, ι, hι0, -, hmono, hproj, ⟨T, hT⟩, hall⟩ := p5_zero_tol_prefix N (by omega)
  have hιM : ι M = N := by
    have hx := congrArg (fun p => p.x.1) hproj
    simp only [proj] at hx
    rw [(z_inv (ι M)).1, (z_inv N).1] at hx
    exact zX_strictAnti.injective (congrFun hx ⟨0, Nat.one_pos⟩)
  have hM : 1 ≤ M := by
    rcases Nat.eq_zero_or_pos M with h | h
    · subst h; omega
    · exact h
  obtain ⟨R, -, hkind, -⟩ := hall T hT
  exact ⟨M, ι, T, hM, hι0, hιM, hT, R, fun j hj => (hkind j hj).1.mpr rfl⟩

/-- The explicit trial map of the prefix: at erased point `j` (major `j + 1`) the trial is the
QP's own committed point `x_{j+2}` with its evaluation and `pred` is the QP's own `pred_{j+1}`.
Criticality measure identically zero here (`n = m = 1`, `c' ≠ 0`). Constant in the radius: it
is the QP map at the tried radius `Δ = 1` only. -/
def zT : TrialMap cmSig where
  trial j _ := (pt (zX (j + 2)), zEval (pt (zX (j + 2))))
  pred j _ := zPred (j + 1)
  crit _ := 0
  crit_nonneg _ := le_rfl

/-- **The trial map conforms with `ι j = j + 1`**: at the one tried radius (`Δ = 1`) the trial
and `pred` are the QP's own answers (`TrialConformN`, P5'a). -/
theorem z_trialConform (N : ℕ) :
    TrialConformN (zCM N) zS zLeaf zA (fun j => j + 1) (N - 1) zT := by
  intro j _ k hk1 hk2 r _
  simp only at hk1 hk2
  have hk : k = j + 1 := by omega
  subst hk
  refine ⟨fun h => absurd h (by simp [zLeaf, Leaf.label]), fun _ => ⟨?_, ?_⟩⟩
  · show (pt (zX (j + 2)), zEval (pt (zX (j + 2)))) = ((zS (j + 1 + 1)).x, (zS (j + 1 + 1)).ev)
    rw [(z_inv (j + 1 + 1)).1, (z_inv (j + 1 + 1)).2.1]
  · obtain ⟨-, -, -, -, -, -, hctx⟩ := vOut_plain (cfg := zCM N) (s := zS (j + 1))
      (a := zA (j + 1)) rfl rfl (z_notZero _ rfl (j + 1)) rfl
    rw [hctx]
    show zPred (j + 1) = (zA (j + 1)).predT.toR
    exact (rv_toR _).symm

/-! ## 7. P5'b: the two counts instantiate (their per-stretch content is vacuous here) -/

/-- **P5'b instantiated on the prefix** (added and REVIEWED 2026-12-18 by check): `regime5_fStretch_count`
and `regime5_combined_count` take the same run hypotheses as `extract_prefix` plus
`0 < σA < 1`, and both apply. VACUOUS in their per-stretch counts: criticality measure
identically zero here (`n = m = 1`, `c' ≠ 0`), so the premise `0 < ε ≤ χ` never holds on a
non-empty stretch. Only the run-level parts (the extraction, the conforming map, the resume
count `≤ maxEntries`) carry content. -/
theorem p5b_zero_tol (N : ℕ) (hN : 1 ≤ N) :
    (∃ (M : ℕ) (ι : ℕ → ℕ), ι 0 = 1 ∧ ι M ≤ N ∧ (∀ j < M, ι j < ι (j + 1)) ∧
      ∃ T, TrialConformN (zCM N) zS zLeaf zA ι M T) ∧
    (∃ (M : ℕ) (ι : ℕ → ℕ), ι 0 = 1 ∧ ι M ≤ N ∧ (∀ j < M, ι j < ι (j + 1)) ∧
      (∃ T, TrialConformN (zCM N) zS zLeaf zA ι M T) ∧
      ((Finset.range M).filter (fun j => (endLeaf zLeaf ι j).resumes = true)).card ≤
        (zCM N).maxEntries) := by
  have hσ0 : 0 < (zCM N).K.σA := by norm_num [zCM, zCfg, cmCfg, cmK]
  have hσ1 : (zCM N).K.σA < 1 := by norm_num [zCM, zCfg, cmCfg, cmK]
  obtain ⟨M, ι, h1, h2, h3, -, -, h4, -⟩ :=
    regime5_fStretch_count (P := cmP) (z_valid N) (WithTop.coe_lt_top _) cm_PK hσ0 hσ1
      z_rs22 z_qp15 (z_init N) z_hnn0 (z_runN N) le_rfl hN (fun k hk _ => z_wd N k hk)
      (fun k _ _ => z_reg5 N k)
  obtain ⟨M', ι', g1, g2, g3, -, -, g4, g5, -⟩ :=
    regime5_combined_count (P := cmP) (z_valid N) (WithTop.coe_lt_top _) cm_PK hσ0 hσ1
      z_rs22 z_qp15 (z_init N) z_hnn0 (z_runN N) le_rfl hN (fun k hk _ => z_wd N k hk)
      (fun k _ _ => z_reg5 N k)
  exact ⟨⟨M, ι, h1, h2, h3, h4⟩, ⟨M', ι', g1, g2, g3, g4, g5⟩⟩

/-- **P5'b instantiated, the erased range read from the driver forms** (added and REVIEWED
2026-12-18; it applies the forms strengthened on 2026-12-18). For `N ≥ 2`, the
`proj (seq (ι M)) = proj (seq N)` that `regime5_fStretch_count` and `regime5_combined_count` now
export gives, from their statements alone, `ι M = N` and `1 ≤ M`: the erased range reaches the
last state and is not empty (the iterates are pairwise distinct). The per-stretch counts stay
VACUOUS: criticality measure identically zero here (`n = m = 1`, `c' ≠ 0`). -/
theorem p5b_zero_tol_reach (N : ℕ) (hN : 2 ≤ N) :
    (∃ (M : ℕ) (ι : ℕ → ℕ), 1 ≤ M ∧ ι 0 = 1 ∧ ι M = N ∧
      ∃ T, TrialConformN (zCM N) zS zLeaf zA ι M T) ∧
    (∃ (M : ℕ) (ι : ℕ → ℕ), 1 ≤ M ∧ ι 0 = 1 ∧ ι M = N ∧
      (∃ T, TrialConformN (zCM N) zS zLeaf zA ι M T) ∧
      ((Finset.range M).filter (fun j => (endLeaf zLeaf ι j).resumes = true)).card ≤
        (zCM N).maxEntries) := by
  have hσ0 : 0 < (zCM N).K.σA := by norm_num [zCM, zCfg, cmCfg, cmK]
  have hσ1 : (zCM N).K.σA < 1 := by norm_num [zCM, zCfg, cmCfg, cmK]
  have reach : ∀ (M : ℕ) (ι : ℕ → ℕ), ι 0 = 1 → proj (zS (ι M)) = proj (zS N) →
      ι M = N ∧ 1 ≤ M := by
    intro M ι hι0 hproj
    have hx := congrArg (fun p => p.x.1) hproj
    simp only [proj] at hx
    rw [(z_inv (ι M)).1, (z_inv N).1] at hx
    have hιM : ι M = N := zX_strictAnti.injective (congrFun hx ⟨0, Nat.one_pos⟩)
    refine ⟨hιM, ?_⟩
    rcases Nat.eq_zero_or_pos M with h | h
    · subst h; omega
    · exact h
  obtain ⟨M, ι, h1, -, -, h4, -, h5, -⟩ :=
    regime5_fStretch_count (P := cmP) (z_valid N) (WithTop.coe_lt_top _) cm_PK hσ0 hσ1
      z_rs22 z_qp15 (z_init N) z_hnn0 (z_runN N) le_rfl (by omega) (fun k hk _ => z_wd N k hk)
      (fun k _ _ => z_reg5 N k)
  obtain ⟨M', ι', g1, -, -, g4, -, g5, g6, -⟩ :=
    regime5_combined_count (P := cmP) (z_valid N) (WithTop.coe_lt_top _) cm_PK hσ0 hσ1
      z_rs22 z_qp15 (z_init N) z_hnn0 (z_runN N) le_rfl (by omega) (fun k hk _ => z_wd N k hk)
      (fun k _ _ => z_reg5 N k)
  obtain ⟨e1, m1⟩ := reach M ι h1 h4
  obtain ⟨e2, m2⟩ := reach M' ι' g1 g4
  exact ⟨⟨M, ι, m1, h1, e1, h5⟩, ⟨M', ι', m2, g1, e2, g5, g6⟩⟩

end ZeroTol

end

end SqpDriver

end GlobalizationProofs
