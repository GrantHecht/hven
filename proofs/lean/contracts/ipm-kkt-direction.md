# Contract sheet: `Dir`, the KKT factorization, the step solve and the SOC back-solve (O-2/O-3)

Code pin `f651ed1f8`. UNREVIEWED (P0). Abbreviations are in `README.md` (IPM section).

## Scope

As far as the ladder and the recovery dispatch branch on them:

- the inertia-correction ladder's outcome (`factor_impl`, IS:4281-4296) and the dense step guard's
  re-run (IS:4476-4506);
- the step solve and its usability (`GoodStep`, IS:4476-4528);
- the transformations applied to the raw solution before the ladder (IS:4530-4561) and the
  fraction-to-boundary pre-scale and step cap (IG:866-958, 967-992; IS:4616-4643);
- the SOC correction's back-solve on the live factorization (IG:1442-1478).

The PROBE predictor solve inside the classic governor (IG:1232-1255) belongs to `Gov`; it does not
feed the ladder. The inertia ladder's internals (Zfac cycling, the perturbation schedule) are
opaque.

## Lean signature (text)

```lean
inductive FacInfo | ok | numeric | hard            -- Eigen::Success / NumericalIssue / other

structure DirOut where
  stopped   : Bool       -- h_facs == kLadderStopped (token between ladder attempts)
  exhausted : Bool       -- kkt_exhausted
  info      : FacInfo    -- after the inertia ladder and, on the dense arm, the guard's re-run
  finite    : Bool       -- isfinite(DXSL.squaredNorm()) on info = ok
  dd        : ℝ          -- the ladder's dirderiv on the FTB-scaled (capped) direction
  -- the direction itself is OPAQUE (TrialCtx); the ladder sees it only through TrialEv

-- The model's DispIn fields are read off DirOut:
--   noNum := info ≠ ok;  numeric := info = numeric;  finiteDir := finite;  exhausted := exhausted
def dirOracle (i : DirIn) (o : DirOut) : Prop := KD_1 i o ∧ … ∧ KD_12 i o
```

## C++ anchors (verified at `f651ed1f8`)

- Factorization + ladder outcome: IS:4281-4298. Stop between attempts: IS:4290-4296.
- No numerics: IS:4305-4306; dense guard IS:4476-4506; numeric/hard split IS:4507-4520;
  `DXSL := 0, α := 0` IS:4521-4524; `GoodStep` IS:4528.
- Pre-ladder transformations: far-slack IS:4530-4539; bound duals IS:4541-4548; nested elastics
  IS:4550-4561.
- FTB: `max_primal_dual_step` IG:866-958; guard and call IG:980-982; capped path IS:4616-4632;
  plain path IS:4633-4643; no ladder on `!GoodStep` IS:4644-4646.
- Forced rejection on exhaustion: IS:4648-4658.
- SOC back-solve: IG:1442-1478.

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| KD-1 | **Outcome record.** One factorization episode per iteration yields `(stopped, exhausted, info)`; `exhausted` is also an out-parameter of the dense guard's re-run, which can set it (IS:4482-4484). [R] | IS:4281-4298, 4481-4506 | yes: **TRACE @ IS:4528**: `exhausted`, `info`, `stopped` | `DispIn.exhausted / noNum / numeric` |
| KD-2 | **Stop between ladder attempts.** `stopped` abandons the iteration (`honour_stop`, `break`) before any μ update or ladder. [R] | IS:4290-4296 | yes: **TRACE** (label `stopExit`, P2) | none in P1 (P2 `stopExit`) |
| KD-3 | **No numerics.** `noNum := info ≠ Success` after the ladder, or after the dense guard's re-run; `numeric := info = NumericalIssue`; otherwise the failure is a hard backend error. [R] | IS:4305, 4501-4504, 4518-4520 | yes: **UNIT/TRACE**: `info` against the split | dispatch arm A and `noDirHard` |
| KD-4 | **No numerics ⇒ no direction.** `DXSL := 0`, `α := 0`, `GoodStep := false`; no ladder and no chain run. If the inertia ladder already left no numerics (IS:4305), the governor ran only its tail at the current μ (no update, no μ-event, BG-1). If the **dense guard's re-run** set it (IS:4501-4504), the governor had already run (IS:4395-4415): μ may have moved and a μ-event reset may have fired in this iteration. [R] | IS:4305, 4395-4428, 4501-4504, 4521-4528, 4644-4646 | yes: **ASSERT @ IS:4528**: `kkt_no_numerics → !GoodStep && alpha == 0` | `dispatch`; `inertia_dispatch_alpha_zero` |
| KD-5 | **Usability.** `GoodStep := ¬noNum ∧ isfinite(‖DXSL‖²)`. A non-finite direction runs no ladder (`Citer.h_facs := −1`) and ends DIVERGING at the loop tail (P2). [R] | IS:4528, 4644-4646, 5041-5042 | yes: **TRACE @ IS:4528** | `DispIn.good`; `noDirNonfinite` |
| KD-6 | **Exhausted inertia with a usable step still runs the ladder.** On `exhausted ∧ GoodStep` the ladder runs in full (and may register an accept in the acceptance state); then `Citer.accepted := false` and the dedicated dispatch runs instead of the chain. [R] | IS:4616-4658, 4733 | yes: **TRACE @ IS:4657**: the ladder's `accepted` before the force (not observable after IS:4658: FLAG in the labels file) | `phantom_register_breaks_membership`; `inertia_dispatch_alpha_zero`; design correction 2 |
| KD-7 | **FTB pre-scale (transcribed).** When `ic > 0 ∨ bounds ∨ nested-active`, the slack, bound-distance and (nested) elastic caps give `Smax`, `Lmax`; the KKT blocks are scaled in place per `step_length_rule`; `alphap := Smax`, `alphad := Lmax`. The ladder runs on the scaled direction. Positivity of the scaled slacks along `α ∈ (0, 1]` is `IpmStepRules.ftb_keeps_positive` (τ ∈ (0, 1), OCI:210). [R] | IG:866-958, 980-982; OCI:210 | yes: **UNIT** (IpmStepRules already covers the kernel) | TE-4 (`btest` finite over ℝ); `ladder` |
| KD-8 | **The capped path.** If `step_cap < 1`: FTB, then `DXSL *= step_cap`, `alphap *= step_cap`, `alphad *= step_cap`, then the ladder without a second FTB. Every ladder α is relative to the capped direction. [R] | IS:4616-4632 | yes: **TRACE @ IS:4630**: `step_cap` | `CapS`; `commit_alpha_cases` (α relative to the capped main direction) |
| KD-9 | **SOC back-solve.** Each correction solves the **live** factorization once (`dsoc := −solve(rhs_soc)`); a non-finite `dsoc` ends the correction with `(false, +∞)`. Far-slack recovery and the FTB re-scale follow; the post-rollback step cap is **not** applied. [R] | IG:1442-1478 | yes: **TRACE @ IG:1452**: finiteness; `step_cap` at the call | `SocCorr.nonfiniteDir / dir`; design correction 6 |
| KD-10 | **Opaque pre-ladder transformations.** The far-slack multiplier recovery, the bound-dual direction and the nested elastic recovery transform `DXSL` (or side state) before FTB; P1 sees their result only through `dd` and `TrialEv`. [R] | IS:4530-4561 | yes: **TRACE**: `DXSL` hash after IS:4561 | none in P1 (opacity row) |
| KD-11 | **dirderiv per direction.** The ladder recomputes `dd = prim_dual_grad · dir.primals_slacks` for whatever direction it is handed; for the extended call `k` that is `dot(RHS-grad, fl(scale_k·DXSL))`, which the model writes `scale_k·dd` (exact over ℝ; IFP-4 for FP). SOC's `dd` is per correction, carried by the answer `SocCorr.dir`. [R] | IG:1043, 1560-1564, 1489-1492 | yes: **TRACE @ IG:1043**: `(context, dd)` | `extGo`; `socGo` |
| KD-12 | **Totality.** For every iteration the factorization episode yields an outcome record, or the solve throws (out of the model). [I] | IS:4281-4298 | **NOT ASSERTABLE**: a statement about every input; it keeps `dirOracle` non-vacuous | rule 5 consistency model |

**Counts: 12 rows. 11 assertable, 1 not assertable.**

## NOT promised (condition 4)

- **Correct inertia when `exhausted = false`.** That is the factorization's own claim; the model
  never relies on it.
- **Descent** (`dd < 0`), or `pred.objective > 0` at any rung.
- **Solve accuracy** (`K·d = −r` to any tolerance), and finiteness of `DXSL` on `info = ok`.
- **A usable SOC direction**, or that a correction reduces the violation.
- **Determinism** of the factorization (orderings, threads) or of the solve.
- **That `exhausted` and `info` are independent**, or any correlation between them.
- **That the cap bounds every committed step.** SOC commits are not capped (KD-9).
