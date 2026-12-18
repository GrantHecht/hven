# Contract sheet: floating-point evaluation of the driver's own arithmetic

Code pin `907091f84` (re-pinned from `ef0cc6796` on 2026-12-17, README correction 35). P0 APPROVED (2026-12-14); P1 revisions REVIEWED 2026-12-18 (second independent review). Abbreviations are in `README.md`.

## Scope

The model is over ℝ (with `ℝ∞` for the radius, condition 5), which is PROCESS rule 7's
convention. The driver runs in IEEE-754 binary64. This sheet lists every place where the
difference matters to a **routing decision** or to a P2 discharge. For each place it says
whether the ℝ statement holds **exactly** in floating point, or is a **disclosed gap** that every
theorem docstring citing the row must repeat. It is not an oracle in the nondeterministic sense.
It is the contract between the ℝ model's arithmetic and the code's.

## Lean signature (text, not compiled)

```lean
-- The radius: extended reals, ⊤ ↔ +inf. NaN is excluded by FP-5, so ℝ∞ needs no NaN point.
abbrev Radius := WithTop ℝ
-- Readings that can be NaN (residuals, f, h of a failed evaluation): an explicit NaN point,
-- with every comparison false on it (negation-safe, FP-15).
inductive ℝ∞ₙ | val (r : WithTop (WithBot ℝ)) | nan
def ℝ∞ₙ.le : ℝ∞ₙ → ℝ∞ₙ → Prop | .val a, .val b => a ≤ b | _, _ => False

-- The one place the model mirrors an FP expression exactly (FP-1):
def shrinkHitsFloor (Δ : Radius) (Δmin : ℝ) : Prop := ∃ r : ℝ, Δ = r ∧ r * (1/2) < Δmin
def shrunk (Δ : Radius) (Δmax : Radius) : Radius := match Δ with | (r : ℝ) => r * (1/2) | ⊤ => Δmax
```

## C++ anchors (verified at `907091f84`)

`shrink_hits_floor`/`shrunk_radius`/`restoration_restart_radius`: S:12623-12629, 12655-12659. The
key-gated `rejected_radius`/`rejection_hits_floor`/`start_of_iteration_radius`: S:12631-12653. Growth:
S:12313-12319, TRH:37-53. Radius writes: S:6190-6194, 8616, 9584, 10971, 12035, 12318, 12322 (and
the snapshot S:12292, with the step norm S:12293). Validation: OC:164-215. Constants: TRH:21-31, 66; RH:38, 106. Box rounding:
S:3052-3068, 10306-10340. No-motion: S:11590-11592, QPP:286-288. Noise floor: S:1371-1375. `h`:
S:678-692. Judge: FC:37-119.

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| FP-1 | **The shrink pair evaluates one product.** `shrink_hits_floor(Δ) = isfinite(Δ) ∧ fl(Δ·0.5) < Δmin`, and `shrunk_radius(Δ) = isfinite(Δ) ? fl(Δ·0.5) : Δmax`. Both use the same expression `delta * kTrShrinkFactor`. So `¬shrink_hits_floor(Δ) → shrunk_radius(Δ) ≥ Δmin` **exactly in IEEE arithmetic**, not only over ℝ. [R] The reject pair (floor test S:11997, shrink S:12035) and the rollback pair (admission S:9566-9567, write S:9584) call `rejection_hits_floor(Δ, s)`/`rejected_radius(Δ, s)` (S:12631-12644); with the experimental key `sqp.trust_region_shrink_to_step` off (the default) they are `shrink_hits_floor(Δ)`/`shrunk_radius(Δ)` exactly. Under the key both evaluate the one product `fl(min(Δ, s)·0.5)` when `Δ` and `s` are finite, so the implication stays exact; the model covers the key at its default only. The rung pair (S:10971, 11193, 11470) keeps `shrink_hits_floor`/`shrunk_radius`. | S:12623-12629, 12631-12644; TRH:27 | yes: **ASSERT** after each of S:9584, 10971, 12035: `st.delta >= opts_.trust_region_min`. **TRACE**: `row.tr_radius` per row (KM-5); the replay checks `≥ trust_region_min` | P2 (f) radius ≥ min, sites W4, W5, W6 |
| FP-2 | **Growth is monotone; overflow is a disclosed edge.** Growth applies only when `isfinite(Δ)` (TRH:40): `Δ := min(fl(2Δ), Δmax)`. Here `fl(2Δ)` is exact unless it overflows to `+∞`. Given `Δ ≤ Δmax`, the result lies in `[Δ, Δmax]`. **Edge:** with `Δmax = +∞` and `Δ > DBL_MAX/2`, growth gives `+∞`, a value the ℝ model (`2Δ` finite) does not produce. [R arithmetic; I reachability, which needs about 10³ binding doublings] | S:12313-12319; TRH:37-53 | yes: **ASSERT @ S:12319**: `old ≤ st.delta ∧ st.delta ≤ Δmax` | P2 (f) W7; the liveness finding (labels file) |
| FP-3 | **The restart radius is a max.** `restoration_restart_radius() = max(Δmin, fl(0.1·base))`, with `base = isfinite(Δinit) ? Δinit : Δmax`. So it is `≥ Δmin` exactly, and it is `+∞` iff `Δinit = Δmax = +∞`. [R] | S:12655-12659; RH:38 | yes: **ASSERT @ S:8616**: `st.delta >= trust_region_min` | P2 (f) W3; RS-8 |
| FP-4 | **The warm clamp is exact.** `Δ := clamp(warm.tr_radius, Δmin, Δinit)` only when `warm_state_ingest ∧ warm.tr_radius ≥ 0` (which excludes NaN). Otherwise `Δ := Δinit`. [R] Then `Δ := start_of_iteration_radius(Δ)` (S:6194, S:12646-12653): the identity with the experimental key `sqp.trust_region_reset` off (the default); under the key `max(Δ, restoration_restart_radius())`, still `≥ Δmin` (FP-3). The model covers the key at its default only. | S:6190-6194, 12646-12653 | yes: **ASSERT @ S:6193**: `Δmin ≤ delta ≤ Δinit` | P2 (f) W1, W2 |
| FP-5 | **Δ is never NaN.** Validation rejects NaN `Δinit`, `Δmax` and `Δmin` (OC:169, 188-189, 202, 208-209; a NaN `Δmax` with `Δinit = +∞` is caught by OC:209). Every write (W1–W7) maps non-NaN to non-NaN: `fl(Δ·0.5)` and `fl(2Δ)` of a non-NaN value are non-NaN, and `min`/`max`/`clamp` of non-NaN values are non-NaN; the key-gated writes (S:6194 and 12322, a `max` of non-NaN values; S:9584 and 12035, `min(Δ, s)·0.5` only with both finite) do the same. [R] (P1, C1: the induction was read write by write over the FP-18 census, W1–W7; each maps a non-NaN radius to a non-NaN radius; the ℝ model's `radius_ge_min_reach` is the same induction) | OC:164-215; the W sites | yes: **ASSERT** with each FP-1 to FP-4 check: `!std::isnan(st.delta)` | the choice of `WithTop ℝ`, with no NaN point, for the radius |
| FP-6 | **Box rounding: committed iterates may sit ulps outside the box.** *(Re-pin to `af040ad00`, UNREVIEWED (bounds re-pin statements, 2026-12-18): the stale trace bound that README correction 40 flagged is resolved. At `af040ad00` every trial is projected onto the box (`project_step_onto_box`, S:1400-1449: a clamped coordinate is set to the bound and one that rounds past it is snapped, S:1430-1435), the failure step included (S:11657-11658), and the commit installs that point (S:12669, 12691); so every committed point is in the box EXACTLY (`box.md` BX-6), F1's `feasTol` excursion and the ulps excursion below are gone, and the trace bound is `box_violation_inf(x) = 0` at every push of a run from an in-box start (`LINUX-WORKLIST.md` FP-6). The exception is a start left off its bounds under `project_start_point = false`, which stays where it is until a step moves it (CHANGELOG at `af040ad00`). The text below is the `907091f84` reading.)* The QP box is `fl(l - x) … fl(u - x)` (AES:837-838). `x + p` for a `p` at a bound can round past `l` or `u`. B2 projects only when the **next** subproblem is non-finite **and** `x` is outside by at most `16·ε·max(1, |bound|, ‖x‖∞)` (S:3052-3068, 10314-10340). No commit projects (S:12359). F1 can additionally leave the box by up to `feasTol` (QP-5; design finding 1). [R code; I that the rounding occurs in shipped runs] | S:3052-3068, 10306-10340, 12359; AES:837-838 | yes, but as an **ε-box TRACE only**: emit `box_violation_inf(x)` per row; the replay asserts it is `≤ 16·ε·scale` outside F1 commits and `≤ feasTol` after F1. An exact-box assert is expected to fail, and that failure is the evidence. | (a) SF-5, now P3 (`SqpDriverBox`, proved and REVIEWED 2026-12-17): ε-box, not exact box; FP-6 is a disclosed tolerance gap of every P3 statement, and BX-1's ASSERT reads at this row's `16·ε·scale` (2026-12-18) |
| FP-7 | **The no-motion test reads the QP's tolerance.** `zero := ¬regionLimited ∧ ‖p‖∞ ≤ qp_no_motion_tol(opts.qp.feasibility_tol, ‖p‖∞)` with `qp_no_motion_tol(t, s) = t·max(1, s)`. That is `‖p‖∞ ≤ qp.feasibility_tol` whenever `qp.feasibility_tol < 1`. It reads **`opts_.qp.feasibility_tol`**, not `common.feasibility_tol`. [R] | S:11590-11592; QPP:286-288 | yes: **TRACE @ S:11592**: `step_norm`, `region_limited` and `zero`; the replay recomputes | Z0, A4, zeroElastic → X3; SqpZeroStep `hs` (P2) |
| FP-8 | **The noise floor is negation-safe.** `floorExit := within(feasTol) ∧ pred ≤ 100·ε·max(1, |f|)`, and a NaN `pred` or `f` refuses. In T10, `pred` is NaN when `p` is unusable (S:11474-11478), so T10 cannot fire on an unusable step. [R] | S:1371-1375, 11474-11479; TRH:28-31 | yes: **UNIT** on `trust_region_floor_exit_applies` (NaN pred, NaN f, boundary) | T10, T13; ST-2 corrected; SE-1 `hforce'` (`request ∨ floorExit`) |
| FP-9 | **`h` is an FP sum.** `h` is accumulated left to right with NaN propagation (S:678-692). The ℝ model's `h` is the exact sum. **Disclosed gap**: a comparison such as `h_new ≤ β·τ` or `h_r ≤ 0.1·h_in` can differ from its ℝ counterpart near equality. [R code; gap by construction] | S:678-692 | **NOT ASSERTABLE** as an equality to the real sum (no exact arithmetic in the driver). It is disclosed in every docstring that compares `h` (rule 7). | all funnel lemmas; F1 gate; RS-7 |
| FP-10 | **The judge's NaN guard comes first.** Any non-finite `f_old`, `f_new`, `h_old`, `h_new` or `pred_df` gives `kReject` with cause `kNonFinite` before any test (FC:51-55). Every later test is written so that NaN cannot pass it. [R] | FC:51-55, 67, 90, 94, 102 | yes: **UNIT** on `FunnelStrategy::judge` with each field NaN or ±∞ | the model's `judge` transcription (`Option` inputs) |
| FP-11 | **Funnel width arithmetic.** `τ := max(τ̄, 1.25·h0)` (FC:27); `τ := (1-κ)·h + κ·τ` (FC:113, 133) with `κ = 0.5`. These are computed in FP, and the model computes them over ℝ. **Disclosed gap**: monotonicity of `τ` under an h-type accept (`h ≤ β·τ → τ' ≤ τ`) holds over ℝ. In FP it holds whenever `fl(0.5h) + fl(0.5τ) ≤ τ`. [I: true for normal values by monotonicity of rounding; not proved here] | FC:27, 113, 133 | **NOT ASSERTABLE** as a universal. A per-run **TRACE** of `width()` before and after each accept can witness monotonicity on runs, but cannot prove it. | `SqpRetraction` lifts; funnel lemmas |
| FP-12 | **The sign of `pred_df` is an FP sign.** `pred = -(g·p + ½·pᵀHp)` (S:1241-1249), evaluated in FP. Its sign near 0 can differ from the ℝ value. **Disclosed gap** for every routing test on `pred > 0` (F1 gate S:11387, `promises_f`, growth). [I] | S:1241-1249, 11387; TRH:43 | **NOT ASSERTABLE** (as FP-9). It is disclosed. | F1, EL-3, C1 growth |
| FP-13 | **The failure-step gate's constants.** `pred > 0 ∨ (hOld > feasTol ∧ h_trial ≤ 0.5·hOld)`. The factor `0.5` is exact, and the comparison is negation-safe (NaN `h_trial` fails). [R] | S:11387-11388; TRH:66 | yes: **TRACE @ S:11408**: label `FAILURE_STEP` with `pred`, `h_trial` and `violation_l1` | F1 |
| FP-14 | **Budget clocks are integers.** `iter + restoration_iters ≥ eff_max_iter` (S:10173), `spent = iter + 1 + restoration_iters` (S:7331), and `max_iterations = (int)(eff_max_iter - spent)` (S:7675) are exact in `Index` arithmetic. `eff_max_iter ≤ opts.common.max_iterations` (S:12125-12127). That field is an `Index`, validated `≤ INT_MAX` (`src/solver/common_options.cpp:43-47`), so the `int` cast at S:7675 does not overflow. [R; I that the SQP validation path calls `validate_common_options`] | S:7331, 7675, 10173, 12125-12127; `src/solver/common_options.cpp:43-47` | yes: **ASSERT @ S:7675**: `eff_max_iter - spent <= INT_MAX` | T4, R1, RS-6 |
| FP-15 | **Non-finite readings are modelled as a NaN point with failing comparisons.** Every gate is written negation-safe: `!(x ≤ t)` forms, and `FeasibilityGates` comparisons are false on NaN (SI:628-629). So the model may read "NaN" as "the test fails", uniformly. [R] | SI:628-629; S:1373, 8273-8276 | yes: **UNIT** per gate helper with NaN inputs (KM-3, FP-8, FP-10) | every guard in the labels file |
| FP-16 | **The resume-reduction gate is an FP product.** `h_r ≤ fl(rrr · h_in)` and `box_r ≤ feasTol` (S:8573-8579). [R] FP-9's gap applies. | S:8573-8579 | yes: **TRACE @ S:8587**: `h_r`, `h_in`, `box_r` | RS-7 |
| FP-17 | **The growth ratio test.** `grows = ¬failure_step ∧ tr_binding ∧ isfinite(Δ) ∧ rule(pred > 0 ∧ actual ≥ 0.75·pred, feasibility_step)`, with `actual = st.ev.f - ctx.f_new` (S:12313). [R] | TRH:37-53; S:12313-12317 | yes: **UNIT** on `trust_region_grows` (each rule; NaN pred) | C1; P2 (f) W7 |
| FP-18 | **Radius write census.** The only writes of `st.delta` are S:6190, 6192, 6194 (through the alias at S:5796), 8616, 9584, 10971, 12035, 12318 and 12322. S:6194 and S:12322 write `start_of_iteration_radius(Δ)`, the identity with `sqp.trust_region_reset` off; S:9584 and S:12035 write `rejected_radius(Δ, s)`, which is `shrunk_radius(Δ)` with `sqp.trust_region_shrink_to_step` off (both keys experimental, default off; the model covers them at their defaults). The aliases at S:6336 and S:6689 are read only (S:6351, 6705, 6860, 6990). No other TU writes it, because `st` is local to `solve_impl_body`. [R, grep plus alias read] | S:5796, 6190-6194, 6336, 6689, 8616, 9584, 10971, 12035, 12318, 12322 | yes: **static check**: a grep census in CI, re-run per re-pin | P2 (f) completeness of the W list |

**Counts: 18 rows. 15 assertable, 3 not assertable.**

## NOT promised (condition 4)

- **ℝ-model comparisons agree with FP comparisons near equality** (FP-9, FP-11, FP-12, FP-16).
- **Exact box invariance of committed iterates** (FP-6). *(UNREVIEWED (bounds re-pin statements, 2026-12-18): promised at `af040ad00` from an in-box start, `box.md` BX-6; this item is the `907091f84` reading.)*
- **The radius stays finite.** With `Δinit = Δmax = +∞` it is `+∞` at every major of a cold solve
  (the liveness finding in `sqp-driver-conformance-labels.md`), and FP-2's overflow edge can
  produce `+∞` from a finite radius when `Δmax = +∞`.
