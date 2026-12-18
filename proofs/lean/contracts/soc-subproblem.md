# Contract sheet: `Soc`, the second-order-correction build and re-solve (non-reduced branch)

Code pin `907091f84` (re-pinned from `ef0cc6796` on 2026-12-17, README correction 35). REVIEWED 2026-12-18 (independent review of the eight base sheets; riders applied, README "Independent review of the base sheets"). Abbreviations are in `README.md`.

**Bounds re-pin to `af040ad00` (UNREVIEWED (bounds re-pin statements, 2026-12-18)).** The rows marked so below are re-pinned to the final code pin `af040ad00` or new there (statements for review, `notes/sqp-bounds-repin-statements.md`; final anchor pass done, README correction 40); every other row keeps pin `907091f84`.

## Scope

The SOC micro-step of design §1.5.f (S:11680-11866). The build has two branches, chosen by
`st.eqb.basis.reduces()` (S:11692-11695):

- **non-reduced**: `build_soc_subproblem` (SER:25-50, SOCH:25-46). **In scope.**
- **reduced**: `build_reduced_soc_subproblem` (S:4906-4928). **Out of scope**, because the
  design does not bring it in. [R] Note: it also copies the box (it calls `build_soc_subproblem`
  at S:4915 and then replaces `be`). Its projection can fail (`ok = false`), which sets
  `refuse_pending` (S:11696-11700), an equality-basis effect.
- **Only SOC-2 is branch-specific** (restated 2026-12-18 at the review). The P0 text asked every
  theorem that consumes SOC rows to carry `¬ eqb.reduces` at every SOC major; no Lean file
  carries that condition, and none needs it. The gate (SOC-1, S:11680-11681) is decided before
  the branch, and the re-solve, its status mapping and the use of its answer (SOC-3, SOC-4, SOC-5,
  S:11704-11865) run on `soc_qp` whichever branch built it. So SOC-1, SOC-4 and SOC-5, the rows
  the proofs consume, hold on the reduced branch too, and SOC-6 already covers it (the reduced
  build copies the box, S:4906-4916). Only SOC-2, the transcribed non-reduced build, is about one
  branch.

The build is driver code the model transcribes (SOC-2). The re-solve is an oracle call on the same
engine and is constrained like `Qp` (SOC-5, SOC-6).

## Lean signature (text, not compiled)

```lean
-- the build is a function the model transcribes (non-reduced branch)
def socBuild (qp : QpData) (cE cI cE' cI' : …) (p : Vec n) (act : Fin mi → Bool) : QpData

structure SocOut (n : ℕ) where
  status : QpStatus          -- after resolve_qp_inexact (S:11727): never `inexact`
  p      : Option (Vec n)
  work   : ℕ × ℕ
  duals  : Duals             -- read by the commit (A3) only

def socOracle : QpIn n → SocOut n → Prop     -- QpIn with lo/up = qp's, Δ := st.delta
```

In Lean (`SqpDriver.lean` §6) the answer is `SocAns`: `status`, `p`, the trial values `ev` at
`x + p_soc`, `seed`, `lamE`, `lamI`, and the relation is `Oracles.soc : QpIn σ → SocAns σ → Prop`.
Because the SOC trial's values are a field of `SocAns`, `AnsOk` constrains them only through
`O.soc`, never through `O.ev` (noted 2026-12-18 at the review). So **EV-2 is not available for
the SOC trial** in the model: no Lean statement may conclude that a non-finite SOC trial has NaN
`f` from `Oracles.Contract`. In the code it holds, because the SOC trial is a `trial_values`
call (S:11820).

## C++ anchors (verified at `907091f84`)

Gate: S:11680-11681. Build: S:11690-11700; SER:25-50; SOCH:25-46. Solve: S:11704-11728. Use:
S:11815-11865. Commit: S:12336-12346. The answer guard on the re-solve's answer (since
`69dd2182c`): the source check `admit_qp_answer` at S:11724 and `demote_unusable_optimal_answer`
at S:11738, so a mis-sized or non-finite optimal SOC answer becomes `numError` before S:11815
reads it (as QP-15 for the main answer; the model's SOC use already requires `socA.p.isSome`).

## Contract rows

| id | statement | code anchor | assertable? | consumed by |
|---|---|---|---|---|
| SOC-1 | **Gate (transcribed).** The SOC is attempted iff `verdict = kReject ∧ second_order_correction ∧ ¬elastic_applied ∧ h_new > h_old ∧ ev_trial.all_finite`. [R] | S:11680-11681 | yes: **TRACE @ S:11682**: the `soc_steps` counter delta per major. The replay checks the gate from the row (`verdict`, `elastic_applied`, `h_trial`, `violation_l1`) | A3 reachability; SE-1 (elastic steps never get an SOC) |
| SOC-2 | **Build (non-reduced, transcribed).** `soc_qp` is a copy of `qp` with only `be` and `bi` changed: `be = -cE(x) - (cE(x+p) - cE(x) - Ae p)`, and `bi_j` is shifted by the same rule **only for `j` active in the rejected solve's `ineq_active`**; every other `bi_j` is copied. `H`, `g`, `Ae`, `Ai`, `lower` and `upper` are unchanged. [R] | SER:25-50; SOCH:25-46 | yes: **UNIT** on `build_soc_subproblem` (the existing SOC tests' shape): compare all blocks except `be`/`bi` bitwise | SOC-6 (same box); SqpTrustRegion T1 |
| SOC-3 | **Same radius, no stop.** The re-solve gets `trust_region_radius := st.delta`, the seed `qs` with `x` zeroed, and the row-accuracy cap. The engine's stop flag is **cleared** for the duration (S:11711-11717), so no stop is observed inside the SOC. [R] | S:11704-11725 | yes: **ASSERT @ S:11726**: the engine's stop flag equals `qp_stop_` after the scope (restored). This needs a test-only accessor, because the engine exposes only `set_stop_flag`. [I] | ENV-3 (T7 has exactly three poll sites, none inside SOC) |
| SOC-4 | **Status range.** After `resolve_qp_inexact` at site `kSoc`, `status ∈ {optimal, iterLimit, infeasible, numError}`. [R] | S:11727-11728; QIAC:151-173 | yes: **ASSERT @ S:11739**: `qs_soc.status != kInexact` | SOC micro-step branch |
| SOC-5 | **Only `optimal` is used, from `x`.** *Re-pin to `af040ad00` (final anchor pass; first re-pinned at `af040ad00`), REVIEWED (statements) 2026-12-18; Part B PROVED 2026-12-18: the SOC point is PROJECTED: `x_soc := project_step_onto_box(x, lower, upper, p_soc)`, over ℝ `σ.clamp (x + p_soc)`, with `qs_soc.x` replaced by the projected step (S:12147-12148); `ev_soc := trial_values(x_soc)` (S:12152); `soc_ctx.pred_df` is the main step's, itself of the projected step (S:12163). Anchors S:12143-12163; the commit's SOC branch S:12668-12678. The text below is the `907091f84` reading. Anchors in this note are at `af040ad00`; the rest of the row is the `907091f84` reading.* If and only if `status = optimal`: `x_soc := x + p_soc` (**not** `x_trial + p_soc`), `ev_soc := trial_values(x_soc)`, and `soc_ctx` is judged with **the original `pred_df`** and the main QP's `region_limited` (S:11815-11835). Otherwise, including when the SOC judge returns `kRestore` ("not promoted", S:11851-11853), the verdict stays the original `kReject` (S:11850-11865). [R] | S:11815-11865 | yes: **TRACE @ S:11835**: `soc_f`, `soc_h` and the reused `pred_df` | A3; SqpTrustRegion T1 ("SOC judged with the original pred_df", transcription lemma) |
| SOC-6 | **Box, within the engine tolerance (relative).** *Re-pin to `af040ad00` (final anchor pass; first re-pinned at `af040ad00`), REVIEWED (statements) 2026-12-18; Part B PROVED 2026-12-18: as QP-3, no longer consumed by the box invariant (the SOC trial is projected, SOC-5, BX-6). Anchors in this note are at `af040ad00`; the rest of the row is the `907091f84` reading.* *Re-pinned to `907091f84` and RESTATED 2026-12-17 (P3 review fix round): the exact form is NOT supported. REVIEWED 2026-12-18 as restated.* `status = optimal ∧ p = some v →` `v` is off the step box by at most `εQP · max(1, |bound|, m)` per violated bound, at SOME magnitude `m ≥ ‖v‖∞`, the certificate's `xmag`, with the **same** `lo, up` as the main QP (SOC-2; the reduced branch copies the box too, S:4906-4916) (`SOC_6 B εQP O := … → ∃ m, ‖v‖ ≤ m ∧ InStepRel B i.ctx εQP m v`, `SqpDriverBox`; RESTATED again 2026-12-17, second review fix: the magnitude was `‖v‖∞` itself; under `hessian_mode = kLbfgsDamped` the SOC solve goes through `QnLiftBridge::solve` (S:11720-11721), the engine solves the lifted problem, and `xmag` is the lifted primal's norm, as QP-3; this is QP-3's and EL-5's form). Both `hessian_mode` values are covered; `εQP` as QP-3. [R] build; [R] engine on the walk (the terminal certificate and the `kInexact` promotion, as QP-3); the re-solve's guard checks size and finiteness only (S:11738). | SER:25-28; SOCH:28-31; S:4906-4916, 11706-11739, 11720-11721; qn_lift_bridge.cpp:251-260 | yes: **ASSERT @ S:11816** (`907091f84`): the relative reading at `epsQP`, as QP-3 | P3 (`SqpDriverBox`): `QpBox` → `accept_inBox` (A3, through `xT_inBox`) and the invariant theorems |
| SOC-7 | **Accepted SOC is committed with its own duals and derivatives.** On `soc_verdict ∈ {AccF, AccH}`: `soc_applied := true`, `ctx := soc_ctx`, and `ev_soc` gets a derivative refresh (S:11836-11849). The commit then sets `x := x_soc`, `λ := lift(qs_soc.λ)` and `seed := qs_soc` (S:12336-12346). [R] | S:11836-11849, 12336-12346 | yes: **TRACE @ S:12074**: label `ACCEPT/SOC` with `soc_applied` | A3; C0 undo (S:12270-12272) |
| SOC-8 | **A rejected SOC judge is harmless to the width.** A `kReject` from `judge` does not change `width_` (FC:51-55 the non-finite reject, added 2026-12-18 at the review; FC:67-79, 97-98, 117-118). It does set `judged_since_` and `width_at_last_judge_ = width_` (FC:42-44), so a later retraction restores the same value. [R] | FC:42-44, 51-55, 67-118 | yes: **UNIT** on `FunnelStrategy`: `judge(reject ctx)` then `retract_last_judgement()` leaves `width()` unchanged | the "at most one mutating verdict" lemma (design §2.2, FH:227-235) |
| SOC-9 | **One re-solve per major.** The SOC micro-step runs at most once per major: there is no loop around S:11680-11866. [R] Totality and non-vacuity are as in QP-11. [I] | S:11680-11866 | **NOT ASSERTABLE** in its totality half, as QP-11. The "at most once" half is a structural fact of the code. | `runMajor` transcription |

**Counts: 9 rows. 8 assertable, 1 not assertable.**

## NOT promised (condition 4)

- **The SOC reduces `h`**, or makes the trial acceptable. This is the Maratos-effect motivation,
  but no row encodes it.
- **The SOC QP is feasible or `optimal`.**
- **`p_soc` is close to `p`**, or has the same active set.
- **The SOC trial is in the window of the main QP**, beyond SOC-6's box and the engine's own
  radius handling. There is no `|p_soc - p|` bound.
- **Anything about the reduced branch** (S:4906-4928).
