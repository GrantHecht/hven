import GlobalizationProofs.SqpDriverP5Witness2D

/-!
# The SQP driver transition model: the two-variable content witness, applied (pin 907091f84)

Status: **witness added 2026-12-18; REVIEWED 2026-12-18** (PROCESS rule 2; an independent review
at `d10467ea2`, no blocking finding, every recorded answer re-derived with exact
fractions; its riders are applied in this header, dated 2026-12-18; riders text REVIEWED
2026-12-18). The theorems it applies keep
their own status (`extract_prefix`, `regime5_fStretch_count`, `regime5_combined_count`,
`sq1_fStretch_count`, `sq1_combined_count`, `sq1_combined_bound`, `extract_hvenCritRun`,
`HvenCritRun.tail`, `sq1_trichotomy_tail`: REVIEWED 2026-12-18; the first strengthening of
`regime5_fStretch_count` and `regime5_combined_count` (2026-12-18, at `d10467ea2`) REVIEWED
2026-12-18; the second strengthening of these two and of `extract_prefix` (the exported stays and
stretch ends, 2026-12-18) REVIEWED 2026-12-18 by check, rider of the 2026-12-18 witness review). No statement is
changed here. Code pin `907091f84`; scope: both experimental radius keys off. The run, the trial
map and the rows: `SqpDriverP5Witness2D` (problem `f = x + y²/2 + y⁴/4`, `c = x + x²`, start `(1/4, 1)`, `Δ = 1`).
Notes: `proofs/lean/notes/sqp-driver-p3p5-statements.md` §3.12, §3.13.

## (A) The shipped tolerances, a finite prefix: the counts

`d2Sh`: `common.feasibility_tol = common.optimality_tol = 1e-6`
(`include/hven/solver/common_options.h:79, :87`), `qp.feasibility_tol = 1e-9`
(`include/hven/qp/qp_types.h:136`); the other fields are `cmCfg`'s valid values. The prefix is
majors `0..3` at the budget `maxIter = 4` (`N = 4`, `K₀ = 1`, `hKN : 1 ≤ 4`), erased points
`j = 0, 1, 2` = states `1, 2, 3`.

**Where the configuration differs from shipped (2026-12-18, review rider), and why each
difference is inert on this run.** Not only the radius fields differ. Anchors at `907091f84`,
`include/hven/sqp/sqp_options.h` unless named:
* the radius: `Δmin = 1/100`, `Δmax = 10` (shipped `trust_region_min = 1e-10`, `:709`;
  `trust_region_max = 1e10`, `:696`); `Δinit = 1` is shipped (`:687`). Inert: the radius stays `1`,
  no shrink reaches the floor and no growth fires; but the floor enters the bounds' constants
  (`Δfl = Δmin`), so the evaluated bounds below depend on it;
* `soc = false` (shipped `second_order_correction = true`, `:133`). Inert: SOC is tried only on a
  rejected trial whose violation increased, and no trial is rejected;
* `qpFailureStep = false` (shipped `qp_failure_step = true`, `:387`). Inert: it is consulted only
  on a failed subproblem, and every QP answer is `optimal`;
* `maxIter = 4` (at the anchors' commit the shipped `max_iterations` was 100,
  `include/hven/solver/common_options.h:97`; the default is 1000 now). Inert
  on majors `0..3`: major `k` is the same at every budget `M > k` (`d2_major`); the budget only
  fixes where the prefix ends (state `4`). The run's answers past major `3` are not asserted;
* `cmCfg`'s restoration and failure fields: `maxFail = 5` (shipped
  `max_consecutive_qp_failures = 3`, `:354`), `maxEsc = 1` (`max_restoration_escapes = 3`,
  `:566`), `rrr = 1/2` (`restoration_resume_reduction = 0.1`, `:452`), `elasticSeed = false`
  (`restoration_elastic_seed = true`, `:588`); `maxEntries = 10` and `growth = ratio` are shipped
  (`:545`, `:571`). Inert: no QP fails, no restoration is entered, no elastic route is taken;
* `warmFullStep = false` (shipped `warm_full_step = true`, `:183`). Inert: the solve is cold
  (`warmIngest = false`), and the mode cannot affect a cold solve;
* `machEps = 1e-6` (the double epsilon in the shipped noise floor). Inert: it is read only by the
  trust-region floor exit, which needs `within = true`, and `within = false` at every state;
* the equality basis: recorded OFF, shipped ON (`equality_basis = true`, `:398`; S:6302). Inert:
  the one row is independent, so the basis drops nothing (`SqpDriverP5Witness2D`, header).

**The QP answers are ARGUED** (2026-12-18, review rider). The Lean proves the pieces, but the
oracle relation `d2O.qp` is the weakest one the contract rows allow and the multiplier `zLam` is a
definition, not a proved KKT row (`SqpDriverP5Witness2D`, header). An independent check with
exact fractions confirmed them: at each major the step is the unique KKT point of the QP, with
the Hessian at the state's multiplier as the code builds it, and the KKT residuals are exactly `0`
at `k = 0..4`.

**The bounds against the run** (2026-12-18, the independent review's evaluation, re-computed
from the definitions). At `ε = 1/200`, `U = 1`, `L = 0`, `τ_a = 100` and the constants below, the
combined bound `N(ε)` of `p5_w2_regime5_combined_reach` evaluates to about `9.8·10¹³` commits
with the witness's radius floor `Δmin = 1/100`, and about `5.5·10²⁷` with the shipped floor
`1e-10`, against 3 actual commits. The f-stretch decrease constant `fDec` of
`p5_w2_regime5_fStretch_reach` is `1.25·10⁻¹⁰`, against an actual decrease of about `1.77·10⁻⁵` on
`[2, 3)`. The counts are worst-case termination guarantees, not rate estimates.

The prefix's facts:
* the zero-step test does not fire on majors `0..3` (`d2Sh_notZero`: `|p_y| ≥ y/4 ≥ 1/728 > 1e-9`);
* the convergence test does not pass on states `0..3` (`d2Sh_h`: `h_k ≥ h_3 > 2.5·10⁻⁶ > 1e-6`; the
  shipped test needs `h ≤ feasTol`, S:10017-10018), so `converged = within = false` are the honest
  readings there; at state `4` the feasibility conjunct passes (`h_4 < 10⁻¹¹`), and the prefix
  ends there. The run's answers past major `3` are NOT asserted at these tolerances.
* `χ ≥ ε = 1/200` at states `0..3` (`d2Sh_chi`: `χ_3 = 1/182 + 1/182³`);
* every commit is a genuine f-type `ACCEPT/F·COMMIT` with `pred > 0`.

Applied, with EVERY hypothesis met:
* `extract_prefix` (`d2Sh_extract`): all run hypotheses (`MajorRef`, `RefConform`, `PK`,
  QP-15, RS-22, `Init`, `HNN`, no watchdog revert, `Regime5` with `JudgedFin` met VACUOUSLY: no
  rejected trial). Its exported coverage `proj (seq (ι M)) = proj (seq N)` and the one-major
  stretches pin `M = 3`, `ι j = 1 + j`; the QP's own map `d2T 1` conforms.
* `sq1_combined_count`, `sq1_combined_bound` on `[0, 3)` (`p5_w2_shipped_combined`) and
  `sq1_fStretch_count` on `[2, 3)` (`p5_w2_shipped_fStretch`), on that extracted run: `χ ≥ 1/200`,
  `L = 0`, `U = 1` (`hU`), `hmem` (`h_a ≤ τ_a = 100`), `τ_a > 0`, L3 (`c₁ = ½`, `κH = 4`, `μc = 1`,
  `ν = 1`, band and above-`ν` rows), L7f (`n = 1`, `M = 9/4`), L7h (`m = 8/9`), L5 (`Δfl = Δmin`)
  and L6 (`γ = ½`, `μ₆ = 1`, from the extraction). The f-stretch gate `hsmall` holds at erased
  point `2` only (`d2Sh_gate`: it fails at `h ≈ 0.043`, `0.0016`), so the f-stretch count is
  applied on `[2, 3)`; the combined count needs no gate.
* `regime5_combined_count` (`p5_w2_regime5_combined_reach`) and `regime5_fStretch_count`
  (`p5_w2_regime5_fStretch_reach`), the driver forms in their strengthened statements (correction
  of 2026-12-18), with every hypothesis met for the map `d2T 1`. Their exported
  `proj (seq (ι M)) = proj (seq N)` pins `M = 3` from the driver forms alone (`d2Sh_iota_reach`),
  so the combined count on `[0, 3)` (three commits `≤ N(ε)`) and the single-stretch count on
  `[2, 3)` are non-vacuous readings of the driver statements. `p5_w2_regime5_combined` and
  `p5_w2_regime5_fStretch` (first stated with `M ≤ 3`) are kept as their weakenings.

**The caveat of the first version, CLOSED 2026-12-18.** `regime5_fStretch_count` and
`regime5_combined_count` exported `ι 0 = K₀`, `ι M ≤ N`, the monotonicity and a conforming map, but
NOT `proj (seq (ι M)) = proj (seq N)` (`extract_prefix` does). So on any run their `M` was pinned
only from above (`M ≤ 3` here), and the per-stretch bound read from the driver form alone could
be about an empty range. Both now export it (strengthenings, names kept), and `M = 3` is read from
their statements (`p5_w2_regime5_combined_reach`, `p5_w2_regime5_fStretch_reach`). Since the
second strengthening (2026-12-18, REVIEWED 2026-12-18 by check, rider of the 2026-12-18 witness review) they also
export that every major of `[K₀, N)` other than the stretch ends is a stay and that each stretch
end commits or resumes, so the 3 erased steps are, from the statements alone, the run's commits
in `[1, 4)`; the theorems here read only the endpoint equation and are unchanged.

**Single-stretch versus combined.** On the three f-type commits of this prefix the single-stretch
count applies only on `[2, 3)`: its gate `hsmall` fails at erased points `0` and `1`
(`h ≈ 0.043` and `0.0016` against `1/2000`, `d2Sh_gate`). The combined count covers `[0, 3)`
with no gate: the practical argument for the combined form.

## (B) Tolerance zero, the infinite run: the extraction and the tail trichotomy

`d2Z`: `qpFeasTol = optTol = feasTol = 0` (a MATHEMATICAL idealization: the shipped option
validation rejects zero tolerances). The run is infinite (`d2Z_run`: every major continues, at the
budget-lifted idealization `UMajorRef`), converges to the KKT point `(0, 0)` with `λ → -1`
(`d2Z_honest`), and no iterate is feasible (`h_k > 0`), so `converged = false` is the honest
reading of the exact test.
* `extract_hvenCritRun` (`K₀ = 0`): every hypothesis met (`UMajorRef`, EQ-9 with `on = id`, held
  vacuously: the basis is recorded off, `SqpDriverP5Witness2D` header,
  `Δmax < ⊤`, `Δinit < ⊤`, QP-15, `Regime5`). Its erased indices are `ι j = ι 0 + j`
  (`d2Z_iota`); the QP's own map `d2T (ι 0)` conforms at every erased point (`d2Z_conform`), and is
  the QP's own map at every radius where the QP is feasible.
* `HvenCritRun.tail` past the last restore and `HvenCritRun.tail_seq`; every extracted step is
  f-type (`d2Z_kind`).
* `sq1_trichotomy_tail` on the tail (`p5_w2_zero_tol`), every hypothesis met: `0 < η = σA < 1`,
  `τ₀ = 100 > 0`, L1 with `L = 0`, `κH = 4`, the three ε-packages L3, L7f, L7h AT `K = 0` (no tail
  index: the rows hold at every point, and at every point the premise `ε ≤ χ` holds for
  `0 < ε ≤ χ_k`, since `χ_k > 0`), L5 (`Δfl = Δmin`), L6 (`γ = ½`, `μ₆ = 1`). The trichotomy's
  first arm (frequently non-f) is FALSE on this run, so its conclusion is the f-arm: `h → 0` and,
  for every `ε > 0`, f-type steps with `χ < ε` recur, while `χ > 0` everywhere and `χ → 0`. The
  f-arm itself follows from `χ → 0`, which the witness proves directly (2026-12-18, review
  rider); what the application adds is that the premise `ε ≤ χ_k` is satisfiable on a convergent
  run and that the first arm is refuted.

## The rejected-first-trial check (done first; outcome: not available cheaply)

* On the planned start `(1/4, 1)` the first trial is accepted at EVERY initial radius: it is the
  unclipped Newton step (`|p| = 1/2`), strictly inside any `Δ ≥ 1`, and it passes the ceiling
  (`h(trial) = p_x² = 25/576`), switching and Armijo, as every major of the run does. A larger
  initial radius changes nothing; a smaller one only clips `p_y` (still accepted, by the same
  three tests) down to `Δ = |p_x| = 5/24`; below that the QP is infeasible (the elastic route).
* On another start, a first trial cannot fail Armijo: at major `0` the state's multiplier is `0`,
  so `ared - pred = -q³(y + q/4) ≥ 0` (`|q| ≤ |y|`), and Armijo is reached only past switching
  (`pred ≥ δh² ≥ 0`). A switching failure gives an h-type accept or a `decrease` reject, which needs
  `h(trial) > β·τ ≥ 99`. The ceiling needs `p_x² > max(100, 1.25·h₀)`, which happens only near the
  singular point `x = -1/2` of the row (`1 + 2x → 0`), where `|p_x| > 10` and the shrunk rung's QP
  is infeasible (the elastic route, outside `Regime5`).
* Major `0` lies outside every extraction anyway (`extract_prefix` takes `1 ≤ K₀`;
  `extract_hvenCritRun` starts at `max(K₀, 1)` or later), so a rejected FIRST trial would not be a
  rung of the extracted ladder: a genuine `m ≥ 1` rung needs a rejection at a major `≥ 1`.

Recorded as a LATER item (a different problem).

**NOT exercised** (rule 5): a rejected rung (`JudgedFin`, `p5_reject` only vacuously; the ungated
ladder only with `m = 0`); the h-type arm on a convergent tail (switching holds at every radius;
`h_coh` is never used); a resume (`r_coh'`, the restoration cap only with zero resumes), a stay, an
undo; the radius floor and growth (the radius stays `1`); the warm keys, B2, SOC, slack reset,
failure steps, the elastic ladder; at the shipped tolerances, any major past `3`. Added
2026-12-18 (review rider): inequality rows and bounds (`mi = 0`, no box, so complementarity and
the dual sign are never non-trivial); the equality basis ON, and the Z0 hand-off (the basis is
recorded off; EQ-9's four clauses hold vacuously, `SqpDriverP5Witness2D`, header); the watchdog;
scaling.

MODEL statements. Tolerance gaps (PROCESS rule 7): ℝ width (FP-11), ℝ `h` (FP-9), `measV` reads
`Rd.toR`, exact ℝ arithmetic (the readings are the QP's own in exact arithmetic only), exact ℝ
halving (FP-1); the trial-family reading of the radius; `σA = η` (H1); `FunnelStrategy` only;
production build only. The budget lift in (B) is an IDEALIZATION: no shipped solve is an infinite
run.
-/

namespace GlobalizationProofs

namespace SqpDriver

noncomputable section

open Classical Filter Topology SqpCriticality

section Witness2DApply

/-! ## (A) shipped tolerances -/

/-- The shipped tolerances: `common.feasibility_tol = common.optimality_tol = 1e-6`,
`qp.feasibility_tol = 1e-9`. -/
def d2Sh : Cfg := d2B (1 / 1000000) (1 / 1000000) (1 / 1000000000)

def d2ShM (M : ℕ) : Cfg := d2BM (1 / 1000000) (1 / 1000000) (1 / 1000000000) M

/-- The first `y`-iterates, exactly. -/
theorem d2Y_vals : d2Y 1 = 1 / 2 ∧ d2Y 2 = 1 / 7 ∧ d2Y 3 = 1 / 182 := by
  refine ⟨?_, ?_, ?_⟩ <;> norm_num [d2Y, d2Ys, d2G, d2H]

/-- The first `x`-iterates, exactly. -/
theorem zX_vals : zX 1 = 1 / 24 ∧ zX 2 = 1 / 624 ∧ zX 3 = 1 / 390624 := by
  refine ⟨?_, ?_, ?_⟩ <;> norm_num [zX, zStep]

/-- `|p_y| ≥ y/4`. -/
theorem d2Ys_abs_ge {y : ℝ} (hy : 0 < y) : y / 4 ≤ |d2Ys y| := by
  have hH := d2H_pos y
  rw [abs_of_neg (d2Ys_bd hy).2]
  unfold d2Ys
  rw [neg_div, neg_neg, le_div_iff₀ hH]
  unfold d2G d2H
  nlinarith [pow_pos hy 3]

/-- `y_k ≥ y_3 = 1/182` and `x_k ≥ x_3 = 1/390624` on states `0..3`. -/
theorem d2Y_ge3 (k : ℕ) (hk : k ≤ 3) : 1 / 182 ≤ d2Y k := by
  rw [← d2Y_vals.2.2]; exact d2Y_strictAnti.antitone hk

theorem zX_ge3 (k : ℕ) (hk : k ≤ 3) : 1 / 390624 ≤ zX k := by
  rw [← zX_vals.2.2]; exact zX_strictAnti.antitone hk

/-- **The zero-step test does not fire on majors `0..3` at `qp.feasibility_tol = 1e-9`**:
`|p_y| ≥ y/4 ≥ 1/728`. -/
theorem d2Sh_notZero : ∀ k < 4, ¬ ZeroStep (d2B (1 / 1000000) (1 / 1000000) (1 / 1000000000))
    (qsE (d2A k)) := by
  intro k hk
  refine d2_notZero (1 / 1000000000) k ?_ _ rfl
  have h1 := d2Ys_abs_ge (d2Y_bd k).1
  have h2 := d2Y_ge3 k (by omega)
  linarith

/-- **The convergence test does not pass on states `0..3`**: `h_k > feasTol = 1e-6`, while the
shipped test needs `h ≤ feasTol` (S:10017-10018). So the recorded `converged = false` and
`within = false` are the honest readings at the shipped tolerances on majors `0..3`. At state `4`
the feasibility conjunct passes (`h_4 ≤ 1e-6`): the prefix ends there. -/
theorem d2Sh_h : (∀ k ≤ 3, 1 / 1000000 < zX k + zX k ^ 2) ∧ zX 4 + zX 4 ^ 2 ≤ 1 / 1000000 := by
  refine ⟨fun k hk => ?_, ?_⟩
  · have := zX_ge3 k hk; nlinarith
  · have h4 : zX 4 = zX 3 + zStep (zX 3) := rfl
    rw [h4, zStep_add (zX_bd 3).1, zX_vals.2.2]
    norm_num

/-- `χ ≥ ε = 1/200` on states `0..3`. -/
theorem d2Sh_chi (k : ℕ) (hk : k ≤ 3) : 1 / 200 ≤ d2G (d2Y k) := by
  have := d2Y_ge3 k hk
  have : 0 ≤ d2Y k ^ 3 := by have := (d2Y_bd k).1; positivity
  unfold d2G; linarith

/-- `hrun`: majors `0..3` are conforming `ACCEPT/F·COMMIT` majors at the budget `4`. -/
theorem d2Sh_run : ∀ k < 4, MajorRef (d2ShM 4) d2O (d2Leaf k) (d2S d2Sh k) (.cont (d2S d2Sh (k + 1))) (d2A k) :=
  fun k hk => ⟨d2_major _ _ _ 4 4 k d2Sh_notZero hk hk, d2_refConform _ rfl rfl _ k⟩

/-- No watchdog revert past the seed major. -/
theorem d2Sh_wd : ∀ k, 1 ≤ k → k < 4 → ¬ WdRev (d2ShM 4) (d2S d2Sh k) (d2A k) := by
  intro k hk hk4
  obtain ⟨j, rfl⟩ : ∃ j, k = j + 1 := ⟨k - 1, by omega⟩
  have := d2_inv_all _ _ _ 4 d2Sh_notZero j (by omega)
  exact noWd_of this.2.1 this.1.2.2.1

/-- `Regime5` on majors `1..3` (`JudgedFin` vacuous: no rejected trial). -/
theorem d2Sh_reg : ∀ k, 1 ≤ k → k < 4 → Regime5 (d2ShM 4) (d2Leaf k) (d2S d2Sh k) (d2A k) :=
  fun k _ hk => d2_reg5 _ rfl rfl _ k (d2Sh_notZero k hk)
    (d2_pre_all _ _ _ 4 d2Sh_notZero (d2ShM 4) rfl rfl k hk.le)

/-- The states of the prefix. -/
theorem d2Sh_seq (k : ℕ) (hk : k ≤ 4) :
    (d2S d2Sh k).x = d2Pt (zX k) (d2Y k) ∧ (d2S d2Sh k).ev = d2Eval (d2Pt (zX k) (d2Y k)) := by
  have := d2_inv _ _ _ 4 d2Sh_notZero k hk
  exact ⟨this.1, this.2.1⟩

theorem d2Sh_tau (k : ℕ) (hk1 : 1 ≤ k) (hk : k ≤ 4) : (d2S d2Sh k).funnel.τ = 100 := by
  obtain ⟨j, rfl⟩ : ∃ j, k = j + 1 := ⟨k - 1, by omega⟩
  exact (d2_inv_all _ _ _ 4 d2Sh_notZero j (by omega)).2.2.1

/-- L1 and L1⁺ (`hU`): `0 ≤ f ≤ 1` at every erased point. -/
theorem d2Phi_nonneg (y : ℝ) : 0 ≤ d2Phi y := by unfold d2Phi; positivity

theorem d2Erased_f_bd (o j : ℕ) :
    0 ≤ (curM (d2T o).toCrit.toLS (d2Erased o j)).φ ∧ (curM (d2T o).toCrit.toLS (d2Erased o j)).φ ≤ 1 := by
  rw [(d2E_cur o j).2]
  obtain ⟨x0, x1⟩ := zX_bd (o + j)
  obtain ⟨y0, y1⟩ := d2Y_bd (o + j)
  refine ⟨by have := d2Phi_nonneg (d2Y (o + j)); linarith, ?_⟩
  unfold d2Phi
  have : d2Y (o + j) ^ 2 ≤ 1 := by nlinarith
  have : d2Y (o + j) ^ 4 ≤ 1 := by nlinarith
  linarith

/-- The erased-run facts of the shipped-tolerance prefix: `extract_prefix` on majors `0..3`
(`K₀ = 1`, `N = 4`), with every stretch one major, so `M = 3` and `ι j = 1 + j`; at the map
`d2T 1` the extracted run is the erased points `d2Erased 1 j`, every step f-type. -/
theorem d2Sh_extract :
    ∃ R : CritPrefix cmP (d2ShM 4).K.σA (d2T 1).toCrit 3,
      (∀ j ≤ 3, R.seq j = d2Erased 1 j) ∧ (∀ j < 3, R.kind j = .fStep) ∧
      (∀ j < 3, (d2ShM 4).Δmin ≤ R.Δstart j) ∧
      (∀ j < 3, ∃ m, R.Δ j = R.Δstart j * (1 / 2) ^ m ∧ ∀ i < m,
        ¬ Acceptable (cmP.strategy cmP.klvUpdate) (d2ShM 4).K.σA (d2T 1).toCrit.toLS (R.seq j)
          (R.Δstart j * (1 / 2) ^ i)) ∧
      TrialConformN (d2ShM 4) (d2S d2Sh) d2Leaf d2A (fun j => 1 + j) 3 (d2T 1) := by
  obtain ⟨M, ι, hι0, hιM, hmono, hproj, -, ⟨T₀, hT₀⟩, hall⟩ :=
    extract_prefix (P := cmP) (d2_valid _ _ _ 4) (WithTop.coe_lt_top _) cm_PK d2_rs22
      d2_qp15 (d2_init (d2ShM 4) rfl d2Sh) (d2_hnn0 d2Sh) d2Sh_run le_rfl (by norm_num) d2Sh_wd d2Sh_reg
  have hι := d2_iota _ _ _ 4 d2Sh_notZero 4 M hmono hιM hT₀
  have hM : M = 3 := by
    have hx := congrArg (fun p : St (Pt d2Sig) ℝ => d2Py p.x.1) hproj
    simp only [proj] at hx
    rw [(d2Sh_seq (ι M) hιM).1, (d2Sh_seq 4 le_rfl).1, d2Py_pt, d2Py_pt] at hx
    have := d2Y_strictAnti.injective hx
    rw [hι M le_rfl, hι0] at this
    omega
  subst hM
  have hιj : ∀ j ≤ 3, ι j = 1 + j := fun j hj => by rw [hι j hj, hι0]
  have hT : TrialConformN (d2ShM 4) (d2S d2Sh) d2Leaf d2A ι 3 (d2T 1) := fun j hj =>
    d2_conformAt _ _ _ 4 d2Sh_notZero 4 1 j (hιj j hj.le) (by rw [hιj (j + 1) hj]; ring) (by omega)
  have hT' : TrialConformN (d2ShM 4) (d2S d2Sh) d2Leaf d2A (fun j => 1 + j) 3 (d2T 1) := by
    intro j hj
    exact d2_conformAt _ _ _ 4 d2Sh_notZero 4 1 j rfl (by ring) (by omega)
  obtain ⟨R, hseq, hcls, hL5, hL6, -, -⟩ := hall (d2T 1) hT
  refine ⟨R, fun j hj => ?_, fun j hj => (hcls j hj).1.mpr rfl, hL5, hL6, hT'⟩
  rw [hseq j hj, hιj j hj]
  simp only [proj]
  rw [(d2Sh_seq (1 + j) (by omega)).1, (d2Sh_seq (1 + j) (by omega)).2,
    d2Sh_tau (1 + j) (by omega) (by omega)]
  rfl

/-- The shipped-tolerance constants: `σA = 10⁻⁴`, `Δmin = 1/100`, `κ = ½`. -/
theorem d2Sh_consts : (d2ShM 4).K.σA = 1 / 10000 ∧ (d2ShM 4).Δmin = 1 / 100 ∧ cmP.κ = 1 / 2 ∧
    cmP.δ = 999 / 1000 := ⟨rfl, rfl, rfl, rfl⟩

/-- The four L-rows at the erased points of a prefix whose states are `d2Erased o j`, in the form
the counts read (`c₁ = ½`, `κH = 4`, `μc = 1`, `ν = 1`, `n = 1`, `m = 8/9`, `M = 9/4`). -/
theorem d2E_rows_on {η : ℝ} {N o : ℕ} (R : CritPrefix cmP η (d2T o).toCrit N)
    (hseq : ∀ j ≤ N, R.seq j = d2Erased o j) :
    (∀ k, 0 ≤ k → k < N → ∀ Δ, 0 < Δ → 1 * (curM (d2T o).toCrit.toLS (R.seq k)).θ ≤ Δ → Δ ≤ 1 →
      Sq1Cert (1 / 2) 4 ((d2T o).toCrit.crit (R.seq k).x) Δ ((d2T o).toCrit.pred (R.seq k).x Δ)) ∧
    (∀ k, 0 ≤ k → k < N → 1 * (curM (d2T o).toCrit.toLS (R.seq k)).θ ≤ 1 → ∀ Δ, 1 < Δ →
      Sq1Cert (1 / 2) 4 ((d2T o).toCrit.crit (R.seq k).x) 1 ((d2T o).toCrit.pred (R.seq k).x Δ)) ∧
    (∀ k, 0 ≤ k → k < N → ∀ Δ, 0 < Δ → 1 * (curM (d2T o).toCrit.toLS (R.seq k)).θ ≤ Δ → Δ ≤ 1 →
      (d2T o).toCrit.pred (R.seq k).x Δ - 1 * (9 / 4) * Δ ^ 2 ≤
        (curM (d2T o).toCrit.toLS (R.seq k)).φ - (trialM (d2T o).toCrit.toLS (R.seq k) Δ).φ) ∧
    (∀ k, 0 ≤ k → k < N → ∀ Δ, 0 < Δ → 1 * (curM (d2T o).toCrit.toLS (R.seq k)).θ ≤ Δ → Δ ≤ 1 →
      (trialM (d2T o).toCrit.toLS (R.seq k) Δ).θ ≤ 1 / 2 * 1 * (8 / 9) * (9 / 4) * Δ ^ 2) :=
  ⟨fun k _ hk => by rw [hseq k hk.le]; exact d2E_L3 o k,
    fun k _ hk => by rw [hseq k hk.le]; exact d2E_L3hi o k,
    fun k _ hk => by rw [hseq k hk.le]; exact d2E_L7f o k,
    fun k _ hk => by rw [hseq k hk.le]; exact d2E_L7h o k⟩

/-- **(A) The combined count on the shipped-tolerance prefix, with content** (the analysis layer
on the extracted run): the 3 commits of the prefix (erased points `0..2`, majors `1..3`), every one
f-type with `χ ≥ ε = 1/200`, satisfy every hypothesis of `sq1_combined_count`/`sq1_combined_bound`
at `c₁ = ½`, `κH = 4`, `μc = μ₆ = 1`, `ν = 1`, `n = 1`, `m = 8/9`, `M = 9/4`, `L = 0`, `U = 1`,
`Δfl = Δmin`, `γ = ½`, and the count holds: no h-type commit, and `3 ≤ N(ε)`. -/
theorem p5_w2_shipped_combined :
    ∃ R : CritPrefix cmP (d2ShM 4).K.σA (d2T 1).toCrit 3,
      (∀ j ≤ 3, R.seq j = d2Erased 1 j) ∧ (∀ j < 3, R.kind j = .fStep) ∧
      ((((Finset.Ico 0 3).filter (fun k => R.kind k = .hStep)).card = 0 ∨
          hGate cmP (max 1 1) (d2ShM 4).K.σA (1 / 200) (1 / 2) 4 1 (8 / 9) (9 / 4) 1
            (d2ShM 4).Δmin (1 / 2) <
          hRho cmP ^ (((Finset.Ico 0 3).filter (fun k => R.kind k = .hStep)).card - 1) *
            (R.seq 0).s) ∧
        (((3 - 0 - ((Finset.Ico 0 3).filter (fun k => R.kind k = .hStep)).card : ℕ) : ℝ) *
            fDecC cmP (max 1 1) (d2ShM 4).K.σA (1 / 200) (1 / 2) 4 1 (8 / 9) (9 / 4) 1
              (d2ShM 4).Δmin (1 / 2)
              (min (R.seq 0).s (cmP.κ * hGate cmP (max 1 1) (d2ShM 4).K.σA (1 / 200) (1 / 2) 4 1
                (8 / 9) (9 / 4) 1 (d2ShM 4).Δmin (1 / 2))) ≤
          (((Finset.Ico 0 3).filter (fun k => R.kind k = .hStep)).card + 1) * (1 - 0))) ∧
      ((3 - 0 : ℕ) : ℝ) ≤
        nEps cmP (hGate cmP (max 1 1) (d2ShM 4).K.σA (1 / 200) (1 / 2) 4 1 (8 / 9) (9 / 4) 1
            (d2ShM 4).Δmin (1 / 2)) (R.seq 0).s 1 0
          (fDecC cmP (max 1 1) (d2ShM 4).K.σA (1 / 200) (1 / 2) 4 1 (8 / 9) (9 / 4) 1
            (d2ShM 4).Δmin (1 / 2)
            (min (R.seq 0).s (cmP.κ * hGate cmP (max 1 1) (d2ShM 4).K.σA (1 / 200) (1 / 2) 4 1
              (8 / 9) (9 / 4) 1 (d2ShM 4).Δmin (1 / 2)))) := by
  obtain ⟨R, hseq, hkind, hL5, hL6, -⟩ := d2Sh_extract
  have hσ0 : 0 < (d2ShM 4).K.σA := by rw [d2Sh_consts.1]; norm_num
  have hσ1 : (d2ShM 4).K.σA < 1 := by rw [d2Sh_consts.1]; norm_num
  have hΔfl : 0 < (d2ShM 4).Δmin := by rw [d2Sh_consts.2.1]; norm_num
  have hnr : ∀ k, 0 ≤ k → k < 3 → R.kind k ≠ .restore := fun k _ hk => by rw [hkind k hk]; simp
  have hχ : ∀ k, 0 ≤ k → k < 3 → (1 / 200 : ℝ) ≤ (d2T 1).toCrit.crit (R.seq k).x :=
    fun k _ hk => by rw [hseq k hk.le]; exact d2Sh_chi (1 + k) (by omega)
  have hL1 : ∀ k, 0 ≤ k → k ≤ 3 → (0 : ℝ) ≤ (curM (d2T 1).toCrit.toLS (R.seq k)).φ :=
    fun k _ hk => by rw [hseq k hk]; exact (d2Erased_f_bd 1 k).1
  have hU : ∀ k, 0 ≤ k → k ≤ 3 → (curM (d2T 1).toCrit.toLS (R.seq k)).φ ≤ 1 :=
    fun k _ hk => by rw [hseq k hk]; exact (d2Erased_f_bd 1 k).2
  obtain ⟨h3, h3hi, h7f, h7h⟩ := d2E_rows_on R hseq
  have hL6' : ∀ k, 0 ≤ k → k < 3 → ∃ j, R.Δ k = R.Δstart k * (1 / 2) ^ j ∧
      ∀ i < j, 1 * (curM (d2T 1).toCrit.toLS (R.seq k)).θ ≤ R.Δstart k * (1 / 2) ^ i →
        ¬ Acceptable (cmP.strategy cmP.klvUpdate) (d2ShM 4).K.σA (d2T 1).toCrit.toLS (R.seq k)
          (R.Δstart k * (1 / 2) ^ i) := fun k _ hk => by
    obtain ⟨m, hm, hrej⟩ := hL6 k hk
    exact ⟨m, hm, fun i hi _ => hrej i hi⟩
  have hτ : 0 < (R.seq 0).s := by rw [hseq 0 (by norm_num)]; show (0 : ℝ) < 100; norm_num
  have hmem : (curM (d2T 1).toCrit.toLS (R.seq 0)).θ ≤ (R.seq 0).s := by
    rw [hseq 0 (by norm_num), (d2E_cur 1 0).1]
    show zX 1 + zX 1 ^ 2 ≤ 100
    have := zX_bd 1; nlinarith
  refine ⟨R, hseq, hkind, ?_, ?_⟩
  · exact sq1_combined_count cmP (d2T 1).toCrit R hσ0 hσ1 (Nat.zero_le 3) le_rfl hnr
      (by norm_num) hχ hL1 hU (by norm_num) (by norm_num) (by norm_num) (by norm_num)
      (by norm_num) (by norm_num) h3 h3hi h7f h7h hΔfl (by norm_num) (by norm_num)
      (fun k _ hk => hL5 k hk) hL6' hτ hmem
  · exact sq1_combined_bound cmP (d2T 1).toCrit R hσ0 hσ1 (Nat.zero_le 3) le_rfl hnr
      (by norm_num) hχ hL1 hU (by norm_num) (by norm_num) (by norm_num) (by norm_num)
      (by norm_num) (by norm_num) h3 h3hi h7f h7h hΔfl (by norm_num) (by norm_num)
      (fun k _ hk => hL5 k hk) hL6' hτ hmem

/-- The f-stretch count's acceptance ceiling and slope at the shipped constants, `ε = 1/200` and
the width `100`: `Δacc = 1/1000` (the `ε/(1 + κH)` term binds), `μ = 1`. -/
theorem d2Sh_accCeil : accCeil (1 / 10000) (1 / 200) (1 / 2) 4 1 (8 / 9) (9 / 4) 1 100 = 1 / 1000 ∧
    accSlope cmP (max 1 1) (1 / 200) (1 / 2) (1 / 1000) = 1 := by
  refine ⟨?_, ?_⟩
  · unfold accCeil; norm_num
  · unfold accSlope; norm_num [cmP]

/-- **The gate `hsmall` holds at erased point `2` only** (state `3`, `h ≈ 2.6·10⁻⁶ ≤ 1/2000`); it
fails at erased points `0` and `1` (`h ≈ 0.043`, `0.0016`). -/
theorem d2Sh_gate : (1 : ℝ) * (zX 3 + zX 3 ^ 2) ≤ min (1 / 2 * (1 / 1000)) (1 / 100) ∧
    ¬ (1 : ℝ) * (zX 2 + zX 2 ^ 2) ≤ min (1 / 2 * (1 / 1000)) (1 / 100) := by
  rw [zX_vals.2.2, zX_vals.2.1]
  constructor <;> norm_num

/-- **(A) The f-stretch count on the shipped-tolerance prefix** (the analysis layer on the
extracted run): on the stretch `[2, 3)` (major `3`) every hypothesis of `sq1_fStretch_count`
holds, the gate `hsmall` included, at the constants of `p5_w2_shipped_combined`; the gate fails on
`[0, 2)`, where only the combined count applies. -/
theorem p5_w2_shipped_fStretch :
    ∃ R : CritPrefix cmP (d2ShM 4).K.σA (d2T 1).toCrit 3,
      (∀ j ≤ 3, R.seq j = d2Erased 1 j) ∧ (∀ j < 3, R.kind j = .fStep) ∧
      ((3 - 2 : ℕ) : ℝ) * fDec (d2ShM 4).K.σA (1 / 200) (1 / 2) 4 (d2ShM 4).Δmin (1 / 2)
          (accCeil (d2ShM 4).K.σA (1 / 200) (1 / 2) 4 1 (8 / 9) (9 / 4) 1 (R.seq 2).s) ≤
        (curM (d2T 1).toCrit.toLS (R.seq 2)).φ - 0 := by
  obtain ⟨R, hseq, hkind, hL5, hL6, -⟩ := d2Sh_extract
  obtain ⟨h3, h3hi, h7f, h7h⟩ := d2E_rows_on R hseq
  have hσ0 : 0 < (d2ShM 4).K.σA := by rw [d2Sh_consts.1]; norm_num
  have hσ1 : (d2ShM 4).K.σA < 1 := by rw [d2Sh_consts.1]; norm_num
  have hΔfl : 0 < (d2ShM 4).Δmin := by rw [d2Sh_consts.2.1]; norm_num
  have hs2 : (R.seq 2).s = 100 := by rw [hseq 2 (by norm_num)]; rfl
  refine ⟨R, hseq, hkind, sq1_fStretch_count cmP (d2T 1).toCrit R hσ0 hσ1 (a := 2) (b := 3)
    (by norm_num) le_rfl (fun k _ hk => hkind k hk) (ε := 1 / 200) (by norm_num)
    (fun k hk hk3 => by rw [hseq k hk3.le]; exact d2Sh_chi (1 + k) (by omega))
    (L := 0) (by rw [hseq 3 le_rfl]; exact (d2Erased_f_bd 1 3).1) (κH := 4) (c₁ := 1 / 2)
    (μc := 1) (ν := 1) (n := 1) (m := 8 / 9) (M := 9 / 4) (by norm_num) (by norm_num)
    (by norm_num) (by norm_num) (by norm_num) (by norm_num)
    (fun k _ hk => h3 k (Nat.zero_le k) hk) (fun k _ hk => h3hi k (Nat.zero_le k) hk)
    (fun k _ hk => h7f k (Nat.zero_le k) hk) (fun k _ hk => h7h k (Nat.zero_le k) hk) hΔfl
    (by norm_num) (by norm_num) (fun k _ hk => hL5 k hk) (μ₆ := 1)
    (fun k _ hk => by
      obtain ⟨m, hm, hrej⟩ := hL6 k hk
      exact ⟨m, hm, fun i hi _ => hrej i hi⟩)
    (by rw [hs2]; norm_num) (fun k hk hk3 => ?_)⟩
  have hk : k = 2 := by omega
  subst hk
  rw [hs2, hseq 2 (by norm_num), (d2E_cur 1 2).1, d2Sh_consts.1, d2Sh_consts.2.1, d2Sh_accCeil.1,
    d2Sh_accCeil.2]
  exact d2Sh_gate.1

/-- The measures of the prefix's states and of the map's trials. -/
theorem d2Sh_meas (s : ℕ) (hs : s ≤ 4) :
    (measV (d2S d2Sh s).ev).θ = zX s + zX s ^ 2 ∧ (measV (d2S d2Sh s).ev).φ = zX s + d2Phi (d2Y s) := by
  rw [(d2Sh_seq s hs).2]; exact measV_d2Pt (zX_bd s).1

theorem d2T_trial_meas (o j : ℕ) (Δ : ℝ) :
    (measV ((d2T o).trial j Δ).2).θ = zX (o + j + 1) + zX (o + j + 1) ^ 2 ∧
      (measV ((d2T o).trial j Δ).2).φ = zX (o + j + 1) + d2Phi (d2Y (o + j) + d2Qy (d2Y (o + j)) Δ) :=
  measV_d2Pt (zX_bd (o + j + 1)).1

/-- The driver-form erased indices: any `ι` the counts export, with a conforming map, is
`ι j = 1 + j` on `[0, M]`, `M ≤ 3`, and `d2T 1` conforms there. -/
theorem d2Sh_iota {M : ℕ} {ι : ℕ → ℕ} (hι0 : ι 0 = 1) (hιM : ι M ≤ 4)
    (hmono : ∀ j < M, ι j < ι (j + 1))
    (hex : ∃ T, TrialConformN (d2ShM 4) (d2S d2Sh) d2Leaf d2A ι M T) :
    M ≤ 3 ∧ (∀ j ≤ M, ι j = 1 + j) ∧ TrialConformN (d2ShM 4) (d2S d2Sh) d2Leaf d2A ι M (d2T 1) := by
  obtain ⟨T₀, hT₀⟩ := hex
  have hι := d2_iota _ _ _ 4 d2Sh_notZero 4 M hmono hιM hT₀
  have hιj : ∀ j ≤ M, ι j = 1 + j := fun j hj => by rw [hι j hj, hι0]
  have hM : M ≤ 3 := by have := hιj M le_rfl; omega
  exact ⟨hM, hιj, fun j hj => d2_conformAt _ _ _ 4 d2Sh_notZero 4 1 j (hιj j hj.le)
    (by rw [hιj (j + 1) hj]; ring) (by omega)⟩

/-- The driver-form erased indices with the exported relation (added and REVIEWED 2026-12-18): with
`proj (seq (ι M)) = proj (seq 4)` (exported by `regime5_combined_count` and
`regime5_fStretch_count` since their correction of 2026-12-18), `M = 3` exactly: the `y`-iterates
are pairwise distinct, so `ι M = 4`, and `ι M = 1 + M`. -/
theorem d2Sh_iota_reach {M : ℕ} {ι : ℕ → ℕ} (hι0 : ι 0 = 1) (hιM : ι M ≤ 4)
    (hmono : ∀ j < M, ι j < ι (j + 1)) (hproj : proj (d2S d2Sh (ι M)) = proj (d2S d2Sh 4))
    (hex : ∃ T, TrialConformN (d2ShM 4) (d2S d2Sh) d2Leaf d2A ι M T) :
    M = 3 ∧ (∀ j ≤ M, ι j = 1 + j) ∧ TrialConformN (d2ShM 4) (d2S d2Sh) d2Leaf d2A ι M (d2T 1) := by
  obtain ⟨-, hιj, hT⟩ := d2Sh_iota hι0 hιM hmono hex
  refine ⟨?_, hιj, hT⟩
  have hx := congrArg (fun p : St (Pt d2Sig) ℝ => d2Py p.x.1) hproj
  simp only [proj] at hx
  rw [(d2Sh_seq (ι M) hιM).1, (d2Sh_seq 4 le_rfl).1, d2Py_pt, d2Py_pt] at hx
  have := d2Y_strictAnti.injective hx
  rw [hιj M le_rfl] at this
  omega

/-- **(A) `regime5_combined_count` on the shipped-tolerance prefix, with `M = 3` read from its
statement** (added and REVIEWED 2026-12-18; it applies the form strengthened on 2026-12-18). Every
hypothesis is met: the run hypotheses of `extract_prefix` (`N = 4`, `K₀ = 1`, `hKN : 1 ≤ 4`,
QP-15, `Regime5` with `JudgedFin` vacuous: no rejected trial), and, for the map `d2T 1` (the QP's
own map at the tried radius `Δ = 1`), at every stretch `[a, b)`: `χ ≥ ε = 1/200`,
`L = 0 ≤ f ≤ 1 = U` (`hU`), the L-rows at `c₁ = ½`, `κH = 4`, `μc = 1`, `ν = 1`, `n = 1`,
`m = 8/9`, `M' = 9/4`, `τ_a = 100 > 0` and `hmem`. The exported
`proj (seq (ι M)) = proj (seq N)` pins `M = 3` (`d2Sh_iota_reach`), so the instance `a = 0`,
`b = M` is the NON-VACUOUS count: the three commits of majors `1..3` are at most `N(ε)`, with no
gate (the single-stretch count covers only `[2, 3)`, `p5_w2_regime5_fStretch_reach`). -/
theorem p5_w2_regime5_combined_reach :
    ∃ (M : ℕ) (ι : ℕ → ℕ), M = 3 ∧ ι 0 = 1 ∧ (∀ j ≤ M, ι j = 1 + j) ∧
      proj (d2S d2Sh (ι M)) = proj (d2S d2Sh 4) ∧
      TrialConformN (d2ShM 4) (d2S d2Sh) d2Leaf d2A ι M (d2T 1) ∧
      ((Finset.range M).filter (fun j => (endLeaf d2Leaf ι j).resumes = true)).card ≤
        (d2ShM 4).maxEntries ∧
      ∀ a b : ℕ, a ≤ b → b ≤ M →
        ((b - a : ℕ) : ℝ) ≤
          nEps cmP (hGate cmP 1 (d2ShM 4).K.σA (1 / 200) (1 / 2) 4 1 (8 / 9) (9 / 4) 1
              (d2ShM 4).Δmin (1 / 2)) (d2S d2Sh (ι a)).funnel.τ 1 0
            (fDecC cmP 1 (d2ShM 4).K.σA (1 / 200) (1 / 2) 4 1 (8 / 9) (9 / 4) 1 (d2ShM 4).Δmin
              (1 / 2) (min (d2S d2Sh (ι a)).funnel.τ
                (cmP.κ * hGate cmP 1 (d2ShM 4).K.σA (1 / 200) (1 / 2) 4 1 (8 / 9) (9 / 4) 1
                  (d2ShM 4).Δmin (1 / 2)))) := by
  have hσ0 : 0 < (d2ShM 4).K.σA := by rw [d2Sh_consts.1]; norm_num
  have hσ1 : (d2ShM 4).K.σA < 1 := by rw [d2Sh_consts.1]; norm_num
  obtain ⟨M, ι, hι0, hιM, hmono, hproj, -, hex, hcap, hall⟩ :=
    regime5_combined_count (P := cmP) (d2_valid _ _ _ 4) (WithTop.coe_lt_top _) cm_PK hσ0 hσ1
      d2_rs22 d2_qp15 (d2_init (d2ShM 4) rfl d2Sh) (d2_hnn0 d2Sh) d2Sh_run le_rfl (by norm_num)
      d2Sh_wd d2Sh_reg
  obtain ⟨hM, hιj, hT⟩ := d2Sh_iota_reach hι0 hιM hmono hproj hex
  refine ⟨M, ι, hM, hι0, hιj, hproj, hT, hcap, fun a b hab hbM => ?_⟩
  have hs : ∀ j ≤ M, d2S d2Sh (ι j) = d2S d2Sh (1 + j) := fun j hj => by rw [hιj j hj]
  refine hall (d2T 1) hT a b (1 / 200) 0 1 4 (1 / 2) 1 1 1 (8 / 9) (9 / 4) hab hbM
    (fun j _ _ => rfl) (by norm_num)
    (fun j _ hj => d2Sh_chi (1 + j) (by omega))
    (fun j _ hj => by
      rw [hs j (by omega), (d2Sh_meas (1 + j) (by omega)).2]
      have := (zX_bd (1 + j)).1; have := d2Phi_nonneg (d2Y (1 + j)); linarith)
    (fun j _ hj => by
      rw [hs j (by omega), (d2Sh_meas (1 + j) (by omega)).2]
      have := d2Erased_f_bd 1 j; rw [(d2E_cur 1 j).2] at this; exact this.2)
    (by norm_num) (by norm_num) (by norm_num) (by norm_num) (by norm_num) (by norm_num)
    (fun j _ _ Δ hΔ _ _ => d2_L3 (1 + j) hΔ) (fun j _ _ _ Δ hΔ => d2_L3hi (1 + j) hΔ)
    (fun j _ hj Δ hΔ hθ hΔ1 => by
      rw [hs j (by omega), (d2Sh_meas (1 + j) (by omega)).1] at hθ
      rw [hs j (by omega), (d2Sh_meas (1 + j) (by omega)).2, (d2T_trial_meas 1 j Δ).2]
      exact d2_L7f (1 + j) hΔ hθ hΔ1)
    (fun j _ hj Δ _ hθ _ => by
      rw [hs j (by omega), (d2Sh_meas (1 + j) (by omega)).1] at hθ
      rw [(d2T_trial_meas 1 j Δ).1]
      exact d2_L7h (1 + j) hθ)
    (by rw [hs a (by omega), d2Sh_tau (1 + a) (by omega) (by omega)]; norm_num)
    (fun _ => by
      rw [hs 0 (by omega), d2Sh_tau (1 + 0) (by omega) (by omega), (d2Sh_meas (1 + 0) (by omega)).1]
      have := zX_bd (1 + 0); nlinarith)

/-- **(A) `regime5_fStretch_count` on the shipped-tolerance prefix, with `M = 3` read from its
statement** (added and REVIEWED 2026-12-18; it applies the form strengthened on 2026-12-18). Every
hypothesis is met on the stretches `[a, b)` with `2 ≤ a` (erased point `2`, major `3`), the gate
`hsmall` included; at `a < 2` the gate fails (`d2Sh_gate`: `h ≈ 0.043`, `0.0016`), so the
single-stretch count does not apply there and the combined count is the bound
(`p5_w2_regime5_combined_reach`, on `[0, 3)`). The exported `proj (seq (ι M)) = proj (seq N)` pins
`M = 3`, so the instance `a = 2`, `b = M` is non-vacuous: one commit. -/
theorem p5_w2_regime5_fStretch_reach :
    ∃ (M : ℕ) (ι : ℕ → ℕ), M = 3 ∧ ι 0 = 1 ∧ (∀ j ≤ M, ι j = 1 + j) ∧
      proj (d2S d2Sh (ι M)) = proj (d2S d2Sh 4) ∧
      TrialConformN (d2ShM 4) (d2S d2Sh) d2Leaf d2A ι M (d2T 1) ∧
      ∀ a b : ℕ, 2 ≤ a → a ≤ b → b ≤ M →
        ((b - a : ℕ) : ℝ) *
            fDec (d2ShM 4).K.σA (1 / 200) (1 / 2) 4 (d2ShM 4).Δmin (1 / 2)
              (accCeil (d2ShM 4).K.σA (1 / 200) (1 / 2) 4 1 (8 / 9) (9 / 4) 1
                (d2S d2Sh (ι a)).funnel.τ) ≤
          (measV (d2S d2Sh (ι a)).ev).φ - 0 := by
  have hσ0 : 0 < (d2ShM 4).K.σA := by rw [d2Sh_consts.1]; norm_num
  have hσ1 : (d2ShM 4).K.σA < 1 := by rw [d2Sh_consts.1]; norm_num
  obtain ⟨M, ι, hι0, hιM, hmono, hproj, -, hex, hall⟩ :=
    regime5_fStretch_count (P := cmP) (d2_valid _ _ _ 4) (WithTop.coe_lt_top _) cm_PK hσ0 hσ1
      d2_rs22 d2_qp15 (d2_init (d2ShM 4) rfl d2Sh) (d2_hnn0 d2Sh) d2Sh_run le_rfl (by norm_num)
      d2Sh_wd d2Sh_reg
  obtain ⟨hM, hιj, hT⟩ := d2Sh_iota_reach hι0 hιM hmono hproj hex
  refine ⟨M, ι, hM, hι0, hιj, hproj, hT, fun a b ha hab hbM => ?_⟩
  have hs : ∀ j ≤ M, d2S d2Sh (ι j) = d2S d2Sh (1 + j) := fun j hj => by rw [hιj j hj]
  have hτa : (d2S d2Sh (ι a)).funnel.τ = 100 := by
    rw [hs a (by omega), d2Sh_tau (1 + a) (by omega) (by omega)]
  refine hall (d2T 1) hT a b (1 / 200) 0 4 (1 / 2) 1 1 1 (8 / 9) (9 / 4) hab hbM
    (fun j _ _ => rfl) (by norm_num) (fun j _ hj => d2Sh_chi (1 + j) (by omega))
    (by
      rw [hs b hbM, (d2Sh_meas (1 + b) (by omega)).2]
      have := (zX_bd (1 + b)).1; have := d2Phi_nonneg (d2Y (1 + b)); linarith)
    (by norm_num) (by norm_num) (by norm_num) (by norm_num) (by norm_num) (by norm_num)
    (fun j _ _ Δ hΔ _ _ => d2_L3 (1 + j) hΔ) (fun j _ _ _ Δ hΔ => d2_L3hi (1 + j) hΔ)
    (fun j _ hj Δ hΔ hθ hΔ1 => by
      rw [hs j (by omega), (d2Sh_meas (1 + j) (by omega)).1] at hθ
      rw [hs j (by omega), (d2Sh_meas (1 + j) (by omega)).2, (d2T_trial_meas 1 j Δ).2]
      exact d2_L7f (1 + j) hΔ hθ hΔ1)
    (fun j _ hj Δ _ hθ _ => by
      rw [hs j (by omega), (d2Sh_meas (1 + j) (by omega)).1] at hθ
      rw [(d2T_trial_meas 1 j Δ).1]
      exact d2_L7h (1 + j) hθ)
    (by rw [hτa]; norm_num) (fun j hj hjb => ?_)
  have hj2 : j = 2 := by omega
  subst hj2
  rw [hτa, hs 2 (by omega), (d2Sh_meas 3 (by omega)).1]
  show accSlope cmP 1 (1 / 200) (1 / 2) (accCeil (1 / 10000) (1 / 200) (1 / 2) 4 1 (8 / 9) (9 / 4) 1
      100) * (zX 3 + zX 3 ^ 2) ≤
    min (1 / 2 * accCeil (1 / 10000) (1 / 200) (1 / 2) 4 1 (8 / 9) (9 / 4) 1 100) (1 / 100)
  rw [d2Sh_accCeil.1, zX_vals.2.2]
  unfold accSlope
  norm_num [cmP]

/-- **(A) `regime5_combined_count` on the shipped-tolerance prefix** (the HEADLINE on the driver,
instantiated; added and REVIEWED 2026-12-18). Every hypothesis is met, as in
`p5_w2_regime5_combined_reach`, of which this is the weakening `M ≤ 3`, kept as first stated. The
caveat of the first version (the driver form did not export `proj (seq (ι M)) = proj (seq N)`, so
`M` was pinned only to `M ≤ 3`) is CLOSED by the correction of 2026-12-18:
`p5_w2_regime5_combined_reach` reads `M = 3` from the strengthened statement. -/
theorem p5_w2_regime5_combined :
    ∃ (M : ℕ) (ι : ℕ → ℕ), ι 0 = 1 ∧ M ≤ 3 ∧ (∀ j ≤ M, ι j = 1 + j) ∧
      TrialConformN (d2ShM 4) (d2S d2Sh) d2Leaf d2A ι M (d2T 1) ∧
      ((Finset.range M).filter (fun j => (endLeaf d2Leaf ι j).resumes = true)).card ≤
        (d2ShM 4).maxEntries ∧
      ∀ a b : ℕ, a ≤ b → b ≤ M →
        ((b - a : ℕ) : ℝ) ≤
          nEps cmP (hGate cmP 1 (d2ShM 4).K.σA (1 / 200) (1 / 2) 4 1 (8 / 9) (9 / 4) 1
              (d2ShM 4).Δmin (1 / 2)) (d2S d2Sh (ι a)).funnel.τ 1 0
            (fDecC cmP 1 (d2ShM 4).K.σA (1 / 200) (1 / 2) 4 1 (8 / 9) (9 / 4) 1 (d2ShM 4).Δmin
              (1 / 2) (min (d2S d2Sh (ι a)).funnel.τ
                (cmP.κ * hGate cmP 1 (d2ShM 4).K.σA (1 / 200) (1 / 2) 4 1 (8 / 9) (9 / 4) 1
                  (d2ShM 4).Δmin (1 / 2)))) := by
  obtain ⟨M, ι, hM, hι0, hιj, -, hT, hcap, hall⟩ := p5_w2_regime5_combined_reach
  exact ⟨M, ι, hι0, hM.le, hιj, hT, hcap, hall⟩

/-- **(A) `regime5_fStretch_count` on the shipped-tolerance prefix** (instantiated; added
and REVIEWED 2026-12-18). Every hypothesis is met on the stretches `[a, b)` with `2 ≤ a` (erased
point `2`, major `3`), the gate `hsmall` included; at `a < 2` the gate fails (`d2Sh_gate`), so the
f-stretch count does not apply there and the combined count is the bound. This is the weakening
`M ≤ 3` of `p5_w2_regime5_fStretch_reach`, kept as first stated; the caveat on `M` of the first
version is CLOSED by the correction of 2026-12-18 (`M = 3` there). -/
theorem p5_w2_regime5_fStretch :
    ∃ (M : ℕ) (ι : ℕ → ℕ), ι 0 = 1 ∧ M ≤ 3 ∧ (∀ j ≤ M, ι j = 1 + j) ∧
      TrialConformN (d2ShM 4) (d2S d2Sh) d2Leaf d2A ι M (d2T 1) ∧
      ∀ a b : ℕ, 2 ≤ a → a ≤ b → b ≤ M →
        ((b - a : ℕ) : ℝ) *
            fDec (d2ShM 4).K.σA (1 / 200) (1 / 2) 4 (d2ShM 4).Δmin (1 / 2)
              (accCeil (d2ShM 4).K.σA (1 / 200) (1 / 2) 4 1 (8 / 9) (9 / 4) 1
                (d2S d2Sh (ι a)).funnel.τ) ≤
          (measV (d2S d2Sh (ι a)).ev).φ - 0 := by
  obtain ⟨M, ι, hM, hι0, hιj, -, hT, hall⟩ := p5_w2_regime5_fStretch_reach
  exact ⟨M, ι, hι0, hM.le, hιj, hT, hall⟩

/-! ## (B) tolerance zero -/

/-- The configuration at TOLERANCE ZERO: `qpFeasTol = optTol = feasTol = 0`. -/
def d2Z : Cfg := d2B 0 0 0

/-- The tolerance-zero configuration's tolerances. -/
theorem d2Z_tol : d2Z.qpFeasTol = 0 ∧ d2Z.optTol = 0 ∧ d2Z.feasTol = 0 := ⟨rfl, rfl, rfl⟩

/-- At tolerance zero the zero-step test never fires; the invariant holds at every state. -/
theorem d2Z_notZero (N : ℕ) : ∀ k < N, ¬ ZeroStep (d2B 0 0 0) (qsE (d2A k)) :=
  fun k _ => d2_notZero0 k _ rfl

theorem d2Z_inv (k : ℕ) : D2Inv k (d2S d2Z k) := d2_inv 0 0 0 k (d2Z_notZero k) k le_rfl

theorem d2Z_tau (k : ℕ) (hk : 1 ≤ k) : (d2S d2Z k).funnel.τ = 100 := by
  obtain ⟨j, rfl⟩ : ∃ j, k = j + 1 := ⟨k - 1, by omega⟩
  exact (d2_inv_all 0 0 0 (j + 1) (d2Z_notZero _) j (by omega)).2.2.1

/-- `hrun`: every major is a budget-lifted conforming major (`M = k + 1`). -/
theorem d2Z_run : ∀ k, UMajorRef d2Z d2O (d2Leaf k) (d2S d2Z k) (.cont (d2S d2Z (k + 1))) (d2A k) :=
  fun k => ⟨k + 1, d2_major 0 0 0 (k + 1) (k + 1) k (d2Z_notZero _) (Nat.lt_succ_self k)
    (Nat.lt_succ_self k), d2_refConform _ rfl rfl _ k⟩

/-- `Regime5` at every major (`K₀ = 0`). -/
theorem d2Z_reg : ∀ k, 0 ≤ k → Regime5 d2Z (d2Leaf k) (d2S d2Z k) (d2A k) :=
  fun k _ => d2_reg5 d2Z rfl rfl _ k (d2_notZero0 k _ rfl)
    (d2_pre_all 0 0 0 k (d2Z_notZero k) d2Z rfl rfl k le_rfl)

/-- The erased indices of any conforming extraction of the tolerance-zero run: `ι j = ι 0 + j`. -/
theorem d2Z_iota {ι : ℕ → ℕ} (hmono : StrictMono ι) {T : TrialMap d2Sig}
    (hT : TrialConform d2Z (d2S d2Z) d2Leaf d2A ι T) : ∀ j, ι j = ι 0 + j := by
  intro j
  induction j with
  | zero => rfl
  | succ j ih =>
    rw [d2_iota_succ 0 0 0 (ι (j + 1)) (d2Z_notZero _) 100 (hmono (Nat.lt_succ_self j)) le_rfl
      (hT j), ih]
    ring

/-- The QP's own map `d2T (ι 0)` conforms at every erased point. -/
theorem d2Z_conform {ι : ℕ → ℕ} (hι : ∀ j, ι j = ι 0 + j) :
    TrialConform d2Z (d2S d2Z) d2Leaf d2A ι (d2T (ι 0)) := fun j =>
  d2_conformAt 0 0 0 (ι 0 + j + 1) (d2Z_notZero _) 100 (ι 0) j (hι j)
    (by rw [hι (j + 1)]; ring) (by omega)

/-- **No h-type step and no restore on the extracted run**: switching holds at every radius
(`d2E_switch`), and a resume re-base would need `h = 100` at a point with `h ≤ 5/16`. -/
theorem d2Z_kind {o : ℕ} (R : HvenCritRun cmP d2Z.K.σA (d2T o).toCrit) {J₀ : ℕ}
    (hseq : ∀ j, R.seq j = d2Erased o (J₀ + j)) : ∀ j, R.kind j = .fStep := by
  intro j
  cases hk : R.kind j with
  | fStep => rfl
  | hStep =>
    obtain ⟨⟨-, hsw, -⟩, -⟩ := R.h_coh j hk
    exfalso; apply hsw
    show cmP.δ * (curM (d2T o).toCrit.toLS (R.seq j)).θ ^ 2 ≤ -(-((d2T o).toCrit.pred (R.seq j).x (R.Δ j)))
    rw [neg_neg, hseq j]
    exact d2E_switch o (J₀ + j) (R.Δ_pos j).le
  | restore =>
    obtain ⟨y, hy⟩ := R.r_coh' j hk
    rw [hseq j, hseq (j + 1)] at hy
    have hs := congrArg (fun st : St (CX d2Sig) ℝ => st.s) hy
    have hx := congrArg (fun st : St (CX d2Sig) ℝ => st.x.2) hy
    simp only [d2Erased] at hs hx
    rw [← hx] at hs
    rw [(measV_d2Pt (zX_bd (o + (J₀ + (j + 1)))).1).1] at hs
    have := zX_bd (o + (J₀ + (j + 1)))
    simp only [FunnelParams.floorRebase] at hs
    rcases max_cases (cmP.rebase _ _) _ with ⟨hm, -⟩ | ⟨hm, -⟩ <;> rw [hm] at hs <;>
      (try simp only [FunnelParams.rebase, cmP] at hs) <;> nlinarith

/-- `χ → 0` along every shift of the run. -/
theorem d2G_tendsto_shift (K : ℕ) : Tendsto (fun k => d2G (d2Y (K + k))) atTop (𝓝 0) := by
  have h1 : Tendsto (fun k => d2Y (k + K)) atTop (𝓝 0) := (tendsto_add_atTop_iff_nat K).mpr d2Y_tendsto
  have h2 : Tendsto (fun k => d2Y (K + k)) atTop (𝓝 0) := by
    simpa only [Nat.add_comm] using h1
  have := h2.add (h2.pow 3)
  simpa [d2G] using this

/-- **Honesty checks of the tolerance-zero run** (not hypotheses): the run converges to the KKT
point `(0, 0)` with `λ → -1`; no iterate is feasible (`h_k > 0`, so the exact convergence test
fails and `converged = false` is its reading); the criticality value is positive at every state;
every step is strictly inside the radius (`regionLimited = false`). -/
theorem d2Z_honest :
    Tendsto zX atTop (𝓝 0) ∧ Tendsto d2Y atTop (𝓝 0) ∧ Tendsto zLam atTop (𝓝 (-1)) ∧
      (∀ k, 0 < zX k + zX k ^ 2) ∧ (∀ k, 0 < d2G (d2Y k)) ∧ (∀ k, ‖d2Step k‖ < 1) := by
  refine ⟨zX_tendsto, d2Y_tendsto, zLam_tendsto, z_h_pos, fun k => ?_, d2_step_inside⟩
  have := (d2Y_bd k).1; unfold d2G; positivity

/-- **(B) The tolerance-zero run, extracted and judged by the tail trichotomy** (added and REVIEWED
2026-12-18). On the infinite budget-lifted run at `qpFeasTol = optTol = feasTol = 0`, every
hypothesis of `extract_hvenCritRun` holds (`K₀ = 0`); the erased indices are `ι j = ι 0 + j`; the
QP's own map `d2T (ι 0)` conforms; the tail past the last restore is a `CriticalityRun` `C` whose
points are the erased points `d2Erased (ι 0) (K + k)`; every hypothesis of `sq1_trichotomy_tail`
holds on `C`, with the rows at `K = 0` (no tail index) and constants `c₁ = ½`, `κH = 4`,
`μc = 1`, `ν = 1`, `n = 1`, `m = 8/9`, `M = 9/4`, `L = 0`, `Δfl = Δmin`, `γ = ½`, `μ₆ = 1`; every
step of `C` is f-type, so the trichotomy's conclusion is its f-arm. Its content: `h → 0` and, for
every `ε > 0`, f-type steps with `χ < ε` recur, while `χ > 0` at every point and `χ → 0`. -/
theorem p5_w2_zero_tol :
    ∃ (ι : ℕ → ℕ) (K : ℕ) (C : CriticalityRun (cmP.strategy cmP.klvUpdate) d2Z.K.σA
        (d2T (ι 0)).toCrit),
      StrictMono ι ∧ (∀ j, ι j = ι 0 + j) ∧ TrialConform d2Z (d2S d2Z) d2Leaf d2A ι (d2T (ι 0)) ∧
      (∀ k, C.seq k = d2Erased (ι 0) (K + k)) ∧ (∀ k, C.kind k = .fStep) ∧
      (∀ k, 0 < (d2T (ι 0)).toCrit.crit (C.seq k).x) ∧
      Tendsto (fun k => (d2T (ι 0)).toCrit.crit (C.seq k).x) atTop (𝓝 0) ∧
      Tendsto (hSeq (d2T (ι 0)).toCrit.toLS C.seq) atTop (𝓝 0) ∧
      ¬ (∃ᶠ k in atTop, C.kind k ≠ .fStep) ∧
      ∀ ε, 0 < ε → ∃ᶠ k in atTop, C.kind k = .fStep ∧ (d2T (ι 0)).toCrit.crit (C.seq k).x < ε := by
  obtain ⟨ι, J₀, hmono, ⟨T₀, hT₀⟩, hall⟩ :=
    extract_hvenCritRun (P := cmP) (K₀ := 0) (d2_valid0 0 0 0) (WithTop.coe_lt_top _)
      (WithTop.coe_lt_top _) cm_PK d2_rs22 d2_qp15 id (d2_init d2Z rfl d2Z) (d2_hnn0 d2Z) d2Z_run
      (fun k => d2_eqb _ _ k (d2_notZero0 k _ rfl)) d2Z_reg
  have hι := d2Z_iota hmono hT₀
  have hT := d2Z_conform hι
  obtain ⟨R, hRseq, hL5, hL6, -, ⟨Kr, hKr⟩⟩ := hall (d2T (ι 0)) hT
  have hseq0 : ∀ j, R.seq j = ⟨(J₀ + j, (d2Pt (zX (ι 0 + (J₀ + j))) (d2Y (ι 0 + (J₀ + j))),
      d2Eval (d2Pt (zX (ι 0 + (J₀ + j))) (d2Y (ι 0 + (J₀ + j)))))),
      (d2S d2Z (ι 0 + (J₀ + j))).funnel.τ⟩ := by
    intro j
    rw [hRseq j, hι (J₀ + j)]
    simp only [proj]
    rw [(d2Z_inv (ι 0 + (J₀ + j))).1, (d2Z_inv (ι 0 + (J₀ + j))).2.1]
  -- the first erased point is past the seed major (its width is the seeded `100`)
  have hpos : 1 ≤ ι 0 + J₀ := by
    by_contra h0
    have e : ι 0 + J₀ = 0 := by omega
    have h1 : (R.seq 1).s = 100 := by
      rw [hseq0 1, show ι 0 + (J₀ + 1) = 1 by omega]; exact d2Z_tau 1 le_rfl
    have h0s : (R.seq 0).s = 0 := by
      rw [hseq0 0, show ι 0 + (J₀ + 0) = 0 by omega]; rfl
    have hx1 := zX_bd 1
    cases hk : R.kind 0 with
    | fStep =>
      obtain ⟨-, he⟩ := R.f_coh 0 hk
      have := congrArg (fun st : St (CX d2Sig) ℝ => st.s) he
      simp only at this
      rw [h1, h0s] at this; norm_num at this
    | hStep =>
      obtain ⟨⟨hm, -, -⟩, -⟩ := R.h_coh 0 hk
      change (trialM (d2T (ι 0)).toCrit.toLS (R.seq 0) (R.Δ 0)).θ ≤ (R.seq 0).s at hm
      rw [h0s, hseq0 0] at hm
      change (measV ((d2T (ι 0)).trial (J₀ + 0) (R.Δ 0)).2).θ ≤ 0 at hm
      rw [(d2T_trial_meas (ι 0) (J₀ + 0) (R.Δ 0)).1, show ι 0 + (J₀ + 0) + 1 = 1 by omega] at hm
      nlinarith
    | restore =>
      obtain ⟨y, hy⟩ := R.r_coh' 0 hk
      have hs := congrArg (fun st : St (CX d2Sig) ℝ => st.s) hy
      have hx := congrArg (fun st : St (CX d2Sig) ℝ => st.x.2) hy
      rw [hseq0 1] at hx
      simp only at hs hx
      rw [h1, h0s, ← hx, (measV_d2Pt (zX_bd (ι 0 + (J₀ + 1))).1).1,
        show ι 0 + (J₀ + 1) = 1 by omega] at hs
      simp only [FunnelParams.floorRebase] at hs
      rcases max_cases (cmP.rebase _ _) _ with ⟨hm, -⟩ | ⟨hm, -⟩ <;> rw [hm] at hs <;>
        (try simp only [FunnelParams.rebase, cmP] at hs) <;> nlinarith
  have hseq : ∀ j, R.seq j = d2Erased (ι 0) (J₀ + j) := by
    intro j
    rw [hseq0 j, d2Z_tau _ (by omega)]
    rfl
  have hkind := d2Z_kind R hseq
  set C := R.tail Kr hKr with hC
  have hCseq : ∀ k, C.seq k = d2Erased (ι 0) ((J₀ + Kr) + k) := fun k => by
    rw [(R.tail_seq Kr hKr k).1, hseq, Nat.add_assoc]
  have hCkind : ∀ k, C.kind k = .fStep := fun k => by rw [(R.tail_seq Kr hKr k).2.1]; exact hkind _
  have hσ0 : 0 < d2Z.K.σA := by show (0 : ℝ) < 1 / 10000; norm_num
  have hσ1 : d2Z.K.σA < 1 := by show (1 / 10000 : ℝ) < 1; norm_num
  have tri := sq1_trichotomy_tail cmP (d2T (ι 0)).toCrit C hσ0 hσ1
    (by rw [hCseq 0]; show (0 : ℝ) < 100; norm_num) (L := 0)
    (fun k => by rw [hCseq k]; exact (d2Erased_f_bd _ _).1) (κH := 4) (by norm_num)
    (fun ε _ => ⟨0, 1 / 2, 1, 1, by norm_num, by norm_num, by norm_num,
      fun k _ _ Δ hΔ hθ hΔ1 => by rw [hCseq k] at hθ ⊢; exact d2E_L3 _ _ Δ hΔ hθ hΔ1,
      fun k _ _ hθ Δ hΔ => by rw [hCseq k] at hθ ⊢; exact d2E_L3hi _ _ hθ Δ hΔ⟩)
    (Δfl := d2Z.Δmin) (γ := 1 / 2) (by show (0 : ℝ) < 1 / 100; norm_num) (by norm_num)
    (by norm_num) (Δstart := fun k => R.Δstart (Kr + k)) (K₀ := 0) (fun k _ => hL5 (Kr + k))
    (μ₆ := 1) one_pos
    (fun k => by
      obtain ⟨m, hm, hrej⟩ := hL6 (Kr + k)
      exact ⟨m, hm, fun i hi _ => hrej i hi⟩)
    (fun ε _ => ⟨0, 1, 9 / 4, 1, 1, by norm_num, by norm_num, by norm_num, by norm_num,
      fun k _ _ Δ hΔ hθ hΔ1 => by rw [hCseq k] at hθ ⊢; exact d2E_L7f _ _ Δ hΔ hθ hΔ1⟩)
    (fun ε _ => ⟨0, 1, 8 / 9, 9 / 4, 1, 1, by norm_num, by norm_num, by norm_num, by norm_num,
      by norm_num, fun k _ _ Δ hΔ hθ hΔ1 => by rw [hCseq k] at hθ ⊢; exact d2E_L7h _ _ Δ hΔ hθ hΔ1⟩)
  have hnf : ¬ (∃ᶠ k in atTop, C.kind k ≠ .fStep) := fun h => by
    obtain ⟨k, -, hk⟩ := (Filter.frequently_atTop.mp h) 0
    exact hk (hCkind k)
  refine ⟨ι, J₀ + Kr, C, hmono, hι, hT, hCseq, hCkind, fun k => by rw [hCseq k]; exact d2E_crit_pos _ _,
    ?_, tri.1, hnf, tri.2.resolve_left hnf⟩
  have := d2G_tendsto_shift (ι 0 + (J₀ + Kr))
  refine this.congr fun k => ?_
  rw [hCseq k]
  show d2G (d2Y (ι 0 + (J₀ + Kr) + k)) = d2G (d2Y (ι 0 + (J₀ + Kr + k)))
  rw [Nat.add_assoc]

end Witness2DApply

end

end SqpDriver

end GlobalizationProofs
