# A complete terminal certificate for the walk's kOptimal (design; 2026-12)

Branch `qp-terminal-cert` from m8 0fb83b5e9. Sections 0-7 are the diagnosis and design as written
for the ruling (no solver code changed then). **Update: the rulings are given, and stage A -- the
certificate implemented as a reading that changes nothing -- is on this branch and measured in
section 8.** It answers the external flip review's
blocker B1 ("kOptimal lacks a complete terminal certificate",
`$HVB_DATA/tmp/flip-review/codex-review-output.md`). It also covers B4 (the row-accuracy cap is
only a polish trigger) and S7 (a strict gray refusal has no reason of its own). Scripts and tables:
`$HVB_DATA/tmp/qp-terminal-cert/` (`cert_eval.py`, `curves.py`, `eval-base2.tsv`,
`curves-base2.md`, `combo.md`, `fo_table.md`, `traces/`). The evaluator and the curve script are
also checked in as `tests/qp/oracle_harness/cert_eval.py` and `cert_curves.py`.

Provenance. The harness passes read here are the farkas-unbounded round's `base2` passes:
`$HVB_DATA/qp-corpus/runs/farkas-unbounded-base2-{Ad,Aq,B}`. Their replay binary is
`$HVB_DATA/tmp/farkas-unbounded/bin/replay-base2`, built from that round's m8 base, and its arms
are `base` (default options) and `on` (`converged_refinement` and `strict_row_certificate` on).
Their class counts equal the brief's figures exactly: base 9 / 13 + 11 band / 0, on 4 / 5 + 10
band / 0. m8 0fb83b5e9 adds only the qp-la-cost retained-analysis change on top, which
`docs/notes/2026-12-walk-degenerate-faces.md` (whose identity it inherits) and the qp-la-cost
round declare numerically neutral. That neutrality is inferred here, not re-measured. All readings
below were recomputed offline in Python from each dump and the replay's exported vectors. No
solver was run in this round.

## 0. Summary

**What the false optima violate (measured, offline, every one).** There are 22 FALSE_OPTIMAL rows
on the m8 default arm and 9 on the exact-step (`on`) arm, plus 21 tolerance-band rows and 12
saddles. Each falls in one of four groups:

1. **Stationarity: the exported multipliers do not price the gradient.** These are all 11 CRESC50
   QPs (default and sqp-qn).
   - The exported residual is 4.7e-5..8.7e-3 relative to the data's gradient scale, and about
     the same relative to the walk's own scale with its multiplier terms.
   - Even the best sign-respecting multipliers leave 1.1e-6..8.6e-6, so the x itself is not a
     KKT point either.
   - The trace shows the route: every one was certified by the **zero-motion disjunct**
     (`||p||inf <= step_tol`). That disjunct never reads stationarity. On a face with a large
     reduced curvature (CRESC50: `H_22 = 1.2e4`) a reduced gradient of order 1e-5 moves x
     by about 3e-10 < step_tol.
2. **Primal: a row violated past `feas_tol`.** These are LEWISPOL rungs 3-6 (7.7e-6), ALLINITC
   sqp-qn m21 (1.8e-6), STEENBRG m59 (7.7e-6) and MSS2 m5 (1.3e-7).
   - Each was certified through the **gray exit** (`optimal_row_gray_exits` = 1 in every trace):
     the row is past 1x `row_tolerance` but inside the 10x structural margin, whose
     regularization footprint `mu |lambda|` excuses up to 1e-5 of the row scale.
   - STEENBRG and MSS2 also fail stationarity (1.4e-2, 8.3e-5).
3. **Complementarity: a positive multiplier on a working inequality the point sits inside**
   (HS84 bands, gap 1.3e-6..6.6e-5 of |f|). The row contract reads working rows one-sided, so
   slack under a price is never read.
4. **Second order: the 12 saddles** (HS88/HS92 restoration QPs, STEENBRB m71).
   - All 12 are first-order exact (every residual about 0).
   - Each solve logged at least one kSuspect inertia verdict, and the suspect-stall gate
     certifies on first-order evidence alone. That the deciding verdict was kSuspect is
     inferred: the trace counts suspect verdicts per solve, not at the exit.

A fifth mechanism produces no false optimum, but a naive test would pay for it in refusals. On the stationary
(non-snapping) disjunct, `price()` sets the pinned columns' z at the pass's EQP answer while the
UN-snapped iterate is exported. The exported z then disagree with the exported x by `(H p)_i`
(BRITGAS, SPANHYD, MESH). Re-pricing z at the exported x, which is free, removes it.

**Recommended test** (4.1-4.2):
- **The bound re-price**, then four readings: P (every row and bound, past rounding,
  row-relative), S (stationarity over the walk's scale), D (dual signs) and C (a complementarity
  gap over `max(1,|f|)`).
- **Tolerances:** `tau_P = 10 feas_tol`, `tau_S = tau_D = 10 opt_tol`, `tau_C = 100 feas_tol`
  (1e-8 / 1e-8 / 1e-7 at the QP defaults).
- **Plus** the SQP's row-accuracy cap over ALL rows when one is handed in, and a TRUSTED inertia
  for nonconvex H.
- **Where:** at the walk's single kOptimal site, and in `refine_on_face`.
- **On failure:** a bounded repair (an unregularized face re-solve accepted by the certificate;
  at most 2 constraint-naming returns per solve). Then a distinct kNumericalError reason the SQP
  routes on: gray row vs structural row (S7), cap, stationarity, sign, complementarity, second
  order.

**What it catches, and what it costs** (section 2.5; before any repair):

| | false optima caught | band caught | correct optima refused |
|---|---|---|---|
| default arm | 22/22 | 11/11 | 28/4689 (0.60 %; A default 6, A sqp-qn 21, MM 1) |
| on arm | 9/9 | 9/10 | 24/4896 (0.49 %; 14/9/1) |

- The 52 refusals split by reading P 42, S 9, D 2, C 2 (pooled over both arms; a refusal can fail
  more than one reading).
- With `tau_P` = 100 `feas_tol` instead, the refusals fall to 9 and 15, and every false optimum
  is still caught.
- The existing non-enforced data half would refuse 177 and 211. A componentwise stationarity
  test would refuse 5-10x more than the normwise one: section 2.5 has the whole curve.
- The saddles need the second-order clause; how many correct nonconvex optima it would refuse
  depends on how often a correct exit is decided by a kSuspect verdict, which is not measured
  (section 6).

## 1. Every way the walk returns kOptimal, and what each one checks (verified by reading)

### 1.1 One producer and one adopter

- **The producer.** `QpEngine::run()` sets `status = QpStatus::kOptimal` at exactly one place,
  `walk_engine.cpp:2223`, at the end of the certified branch of the terminal classification.
- **The adopter.** `QpEngine::run_with_fallback()` (`:163`) is reached only under
  `converged_refinement`. It adopts a second `run()`'s kOptimal by status alone. That second
  answer came out of the same line 2223, so it passed the same gate.
- **A second producer outside the walk.** `QpEngine::refine_on_face()` (`:258`) re-solves a face
  handed to it by the SSN or IPQP tier and returns its point and prices as the answer. The SQP
  keeps the incoming kOptimal status for it (`sqp_solver.cpp:6129`, `:6482`, `:12000`). It checks
  the box and the non-working rows at `feas_tol`, and inertia `kOk`. It reads no multiplier sign:
  the SQP only counts strictly negative refined duals in `ssn_refine_neg_duals`. It is not on the
  default path, but it is an optimal answer that bypasses the walk's gate.

### 1.2 How a pass reaches the classification

A pass reaches the classification by one of two disjuncts (`:1591-1623`):

- **Zero motion:** `||p||inf <= step_tol`. x is snapped onto the EQP answer and the shifts are
  refreshed. The refresh can add working rows after the pass's inertia verdict was taken (the
  header's ORDERING CAVEAT).
- **Stationary on the working set (`stationary_proper`):**
  `free_block_stationarity(x, lambda) <= opt_tol * S_walk` and no structural violation. Nothing
  moves.
- **The stagnation reading never classifies.** Every route out of it is a drop, a resume, or a
  stop with `kIterationLimit`.

It is then classified only if all of the following hold:

1. `drop_worst` releases nothing. Its sign test is **absolute**, `-lambda > opt_tol`. It reads only
   working rows whose shift is 0, and pins. Exempt re-entered members are skipped, and if their
   worst multiplier exceeds `opt_tol * S_walk` the result is kNumericalError
   (`zero_motion_exhausted`).
2. No gray hold is issued.
3. No QPD-P perturbation is active.
4. `worst_structural_violation == 0` after the optional verdict-site face refinement and the
   mu-free refinement.
5. Not a runaway.
6. The pass's inertia verdict is not a trusted kWrong, or it was overruled by the structural convex
   certificate.
7. The zero-multiplier probe drops nothing.
8. If the verdict was kSuspect, the free-block stationarity test holds again.
9. The terminal polish runs if it is opened. It opens when either regularization is positive and
   one of these holds: a row is past 1x, the complementarity product exceeds 100 `feas_tol`,
   stationarity exceeds 1e-3 `opt_tol`, or (under the exact-step options) the row-accuracy cap is
   exceeded.
10. `terminal_certificate_gate` holds. It checks the bound half, then the sign half, then the row
    contract. A row past 1x is deferred up to 16 times (`kGrayReturnBudget`). After that it is
    certified "gray" by default (`optimal_row_gray_exits`), or refused under
    `strict_row_certificate`.

### 1.3 What is checked, in what units, over which rows (all on the EFFECTIVE QP: trust region folded into the box)

| condition | where | units / scale | rows and bounds read | tolerance | gap |
|---|---|---|---|---|---|
| primal, structural | `worst_structural_violation`, gate bound half | row scale `s_j = max(1,|b_j|,||a_j||_1 ||x||inf)` | ALL eq rows (two-sided), ALL ineq rows (one-sided), ALL bounds | `10 x row_tolerance`, `row_tolerance = max(feas s_j, min(mu|lambda_j|, 1e-6 s_j))` | a priced row or bound is excused up to **1e-5 s_j** by the regularization footprint. At mu = 1e-8 any multiplier above 100 s_j earns the full excuse. |
| primal, 1x contract | `worst_row_ratio` (gate) | same | eq rows and **working** ineq rows only (one-sided) | `1 x row_tolerance` | past 1x it is only deferred, then certified gray. Non-working inequalities are read only at 10x. A working row with slack is never read (one-sided) unless `strict_row_certificate` is on. |
| stationarity | KKT-point test; `free_block_stationarity` | normwise inf, over `S_walk = max(1, ||g||, ||Hx||, ||Ae'le||, ||Ai'li||)` | **free columns only** | `opt_tol` | the multiplier terms are in the scale, so large multipliers widen the test. It is read on the pass's point; the polish re-reads it only if it adopts. Pinned columns are never read, and there z is priced at the EQP answer `eqp.x`, not at the exported x (`price()`, `:6954`), so `r_i = (H(x - eqp.x))_i` there is unread. It is not re-read on the exported point. The data half that would re-read it exists (`certificate_reading`) but is NOT enforced (191b6d310). |
| dual signs | drop rule (absolute `opt_tol`); gate sign half (`opt_tol * S_walk`) | relative to `S_walk` | working rows and pins | `opt_tol` | rows with a positive shift are skipped by the drop rule; the gate reads them. Off-working multipliers are zero by construction (`price`, export). |
| complementarity | none as such | -- | -- | -- | **Unchecked.** A working inequality with a positive multiplier may sit strictly inside its row (one-sided reading). A pinned bound sits on its bound exactly. The polish's product reading only opens the polish. |
| row-accuracy cap h_k | polish trigger only (`:2124`), option-on only | l1, unscaled, engine units | eq rows (first `eq_rows`) and **working** ineq rows | `max(cap, floor)` | there is no post-check: a failed, rejected or unadopted polish still certifies. Non-working inequality rows are omitted from the reading (B4). |
| second order | the pass's inertia verdict on the WORKING face; zero-multiplier probe; convex overrule | inertia counts | the working set (weakly active members included) | trusted kOk, or kSuspect with the stationarity re-read | PD of the reduced Hessian on the working face's null space. Weakly active members shrink that space below the critical cone's span. A kSuspect verdict certifies on first-order evidence alone. The verdict can be one refresh stale. |

### 1.4 What the regularization does to the exported multipliers

- **The regularized row identity.** The EQP is solved with `-mu I` in the (2,2) block and a
  proximal `delta I` term. A working row therefore satisfies `a_j'x - mu lambda_j = b_j` up to the
  refinement. The row residual against the true QP is `mu |lambda_j|`, which `row_tolerance`
  excuses up to 1e-6 `s_j` (1x) and 1e-5 `s_j` (structural).
- **Where it is removed, and where not.** The EQP-site unregularized polish (`polish_eqp_core`) and
  the terminal polish remove it only where they are adopted. The terminal polish is adopted only
  if no residual worsens by more than 4x, one improves by 4x, and its rows are no worse.
  Otherwise the exported pair is the regularized one.
- **What the returned pair does not satisfy.** It is not checked against the unregularized system
  anywhere at the exit.
- **The shift homotopy.** Positive shifts on violated rows are read as "being driven". The drop
  rule skips their signs; the gate does not.
- **TR-pinned duals.** They are cleared to zero at export, after the gate (`:3768`). The gate
  therefore saw the real z, but a consumer reading the export does not.
- **On kNumericalError / kInfeasible all multipliers are cleared.**

### 1.5 What the nonconvex case can claim

The pass's verdict is an inertia read on the working face, so kOptimal certifies:

- a first-order KKT point of the working face (to the tolerances above), and
- a reduced Hessian that is positive definite on the null space of the working constraints.

That is a local minimizer only when the working set holds no weakly active member (strict
complementarity). Otherwise the critical cone is larger than that null space, and only the probe's
single-member drops look into it. With a kSuspect verdict, or under the convex overrule (H
structurally PSD), nothing second-order is read.

## 2. Diagnosis: every optimal claim, read against the full KKT conditions (measured)

### 2.1 Method

- **Population.** Every (QP, arm) whose replay status is `optimal` in the six base2 passes:
  - A default: 2965 QPs x {base, on};
  - A sqp-qn: 3560 x 2;
  - MM: 113 x 2.

  That is 9649 optimal claims, classed by the harness judge at 1e-6 as follows:

  | | correct | FALSE_OPTIMAL | band | saddle |
  |---|---|---|---|---|
  | base | 4689 | 22 | 11 | 5 |
  | on | 4896 | 9 | 10 | 7 |

  ALL the correct optima are read, not a sample.
- **What is read.** `cert_eval.py` reads each dump and the replay's exported
  `(x, lambda_e, lambda_i, z, tr_active)`. It recovers the trust-region duals the walk clears at
  export as the residual on those columns, and computes from the QP data alone (sign convention
  and effective box as `kkt.py`) the readings named in 4.1: primal, `h_lin`, stationarity,
  signs, complementarity, plus the bound re-price, the data half and second order.
  - Stationarity is read in four scalings: data scale `max(1,||g||,||Hx||)`; walk scale (adding
    `||Ae'le||`, `||Ai'li||`); componentwise over the largest term; componentwise over the sum of
    the terms (Oettli-Prager, the SQP guard's form).
  - Every reading is taken past its rounding floor.
  - The data half is `certificate_reading` and its verdict, with the working set approximated by
    the nonzero multipliers.
  - Second order: dense `lambda_min` of H on the null space of the strongly active constraints,
    for nonconvex QPs with n <= 1500.
- **Routes.** `cert_curves.py` turns the readings into refusals per threshold and judged class.
  The certification ROUTE was read from per-minor traces for all 89 claims that are not correct
  or whose exported stationarity exceeds 1e-9 of the walk scale. The traces come from the
  walk-degen landing's trace-replay binary (`$HVB_DATA/tmp/walk-degen/land/bin/g1/
  hven_qp_trace_replay`, the landed walk whose default path section 17.3 of the degenerate-faces
  note shows identical to m8's).
  - Trace data: `traces/`, `parse_tr.py`.
  - Wall-clock: none quoted. Co-run is not used for any assertion.

### 2.2 Every false optimum, band and saddle: what it violates, and what catches it

Readings are relative, as defined in 4.1 (`S*` is stationarity after the bound re-price over the
walk scale). "Caught by" uses the recommended thresholds (P 1e-8, S/D 1e-8, C 1e-7). A row with
two arms lists the base arm's readings; the on arm's are within a factor of 3 of them
(`curves-base2.md` lists both).

| corpus | problem | kind | major | arms | judge | P (row) | h_lin | S* (walk scale) | S (export, data scale) | D* | C* | stat_best (x only) | caught by (tau_P 1e-8, tau_S 1e-8, tau_C 1e-7) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| default | CRESC50 | main | 68 | base | FALSE_OPT D | 3.1e-15 | 8.5e-13 | 2.8e-04 | 4.5e-04 | -0.0e+00 | 6.9e-12 | 8.1e-06 | S |
| default | CRESC50 | soc | 105 | base+on | FALSE_OPT D | 4.9e-16 | 2.6e-14 | 2.0e-03 | 2.3e-03 | -0.0e+00 | 2.1e-13 | 4.0e-06 | S |
| default | CRESC50 | soc | 116 | base+on | FALSE_OPT D | 5.8e-18 | 2.6e-15 | 4.6e-03 | 8.7e-03 | -0.0e+00 | 6.2e-13 | 3.6e-06 | S |
| default | CRESC50 | soc | 139 | base+on | FALSE_OPT D | 1.8e-15 | 1.3e-13 | 2.4e-03 | 2.6e-03 | -0.0e+00 | 4.1e-13 | 3.1e-06 | S |
| default | CRESC50 | soc | 150 | base+on | FALSE_OPT D | 7.5e-16 | 2.4e-14 | 2.9e-03 | 3.0e-03 | -0.0e+00 | 7.4e-14 | 1.5e-06 | S |
| default | LEWISPOL | elastic | 0 | base | FALSE_OPT P | 7.7e-06 | 2.7e-05 | 1.5e-06 | 1.5e-06 | 0.0e+00 | 0.0e+00 | 4.9e-15 | P,S |
| default | LEWISPOL | elastic | 0 | base | FALSE_OPT P | 7.7e-06 | 2.7e-05 | 1.5e-07 | 1.5e-07 | 0.0e+00 | 0.0e+00 | 5.1e-15 | P,S |
| default | LEWISPOL | elastic | 0 | base | FALSE_OPT P | 7.7e-06 | 2.7e-05 | 1.5e-08 | 1.5e-08 | 0.0e+00 | 0.0e+00 | 5.2e-15 | P,S |
| default | LEWISPOL | elastic | 0 | base | FALSE_OPT P | 7.7e-06 | 2.7e-05 | 1.5e-09 | 1.5e-09 | 0.0e+00 | 0.0e+00 | 1.5e-09 | P |
| sqp-qn | ALLINITC | main | 21 | base | FALSE_OPT P | 1.8e-06 | 3.6e-06 | 1.2e-18 | 0.0e+00 | 0.0e+00 | 0.0e+00 | 0.0e+00 | P |
| sqp-qn | CRESC50 | soc | 67 | base | FALSE_OPT DF | 1.6e-12 | 8.1e-10 | 8.5e-04 | 8.5e-04 | -0.0e+00 | 2.3e-11 | 4.1e-06 | S |
| sqp-qn | CRESC50 | main | 77 | base+on | FALSE_OPT DF | 1.0e-12 | 6.0e-10 | 2.6e-03 | 2.8e-03 | -0.0e+00 | 1.8e-11 | 8.6e-06 | S |
| sqp-qn | CRESC50 | soc | 98 | base+on | FALSE_OPT DF | 5.9e-13 | 4.4e-11 | 9.4e-05 | 9.4e-05 | -0.0e+00 | 1.3e-12 | 3.3e-06 | S |
| sqp-qn | CRESC50 | main | 123 | base+on | FALSE_OPT DF | 5.0e-13 | 2.0e-11 | 3.4e-04 | 3.4e-04 | -0.0e+00 | 6.5e-13 | 2.3e-06 | S |
| sqp-qn | CRESC50 | main | 147 | base+on | FALSE_OPT DF | 2.9e-13 | 1.2e-11 | 5.5e-03 | 5.5e-03 | -0.0e+00 | 3.8e-13 | 1.1e-06 | S |
| sqp-qn | CRESC50 | main | 151 | base+on | FALSE_OPT DF | 3.8e-13 | 2.7e-12 | 4.7e-05 | 4.7e-05 | -0.0e+00 | 8.7e-14 | 1.1e-06 | S |
| sqp-qn | LEWISPOL | elastic | 0 | base | FALSE_OPT P | 7.7e-06 | 2.7e-05 | 1.5e-06 | 1.5e-06 | 0.0e+00 | 0.0e+00 | 4.9e-15 | P,S |
| sqp-qn | LEWISPOL | elastic | 0 | base | FALSE_OPT P | 7.7e-06 | 2.7e-05 | 1.5e-07 | 1.5e-07 | 0.0e+00 | 0.0e+00 | 5.1e-15 | P,S |
| sqp-qn | LEWISPOL | elastic | 0 | base | FALSE_OPT P | 7.7e-06 | 2.7e-05 | 1.5e-08 | 1.5e-08 | 0.0e+00 | 0.0e+00 | 5.2e-15 | P,S |
| sqp-qn | LEWISPOL | elastic | 0 | base | FALSE_OPT P | 7.7e-06 | 2.7e-05 | 1.5e-09 | 1.5e-09 | 0.0e+00 | 0.0e+00 | 1.5e-09 | P |
| sqp-qn | MSS2 | elastic | 5 | base | FALSE_OPT D | 1.3e-07 | 2.1e-06 | 8.3e-05 | 8.3e-05 | 0.0e+00 | 0.0e+00 | 5.9e-05 | P,S |
| sqp-qn | STEENBRG | main | 59 | base | FALSE_OPT PD | 7.7e-06 | 4.1e-05 | 1.4e-02 | 1.4e-02 | 0.0e+00 | 0.0e+00 | 6.8e-06 | P,S |
| default | HS88 | rest-main | 9 | base+on | saddle S | 0.0e+00 | 0.0e+00 | 1.4e-44 | 1.4e-44 | 0.0e+00 | 0.0e+00 | 1.4e-44 | (2nd order: 4.4) |
| default | HS88 | rest-main | 14 | base+on | saddle S | 0.0e+00 | 0.0e+00 | 1.4e-44 | 1.4e-44 | 0.0e+00 | 0.0e+00 | 1.4e-44 | (2nd order: 4.4) |
| default | HS92 | rest-main | 9 | base+on | saddle S | 0.0e+00 | 0.0e+00 | 0.0e+00 | 0.0e+00 | 0.0e+00 | 0.0e+00 | 0.0e+00 | (2nd order: 4.4) |
| default | HS92 | rest-main | 22 | base+on | saddle S | 0.0e+00 | 0.0e+00 | 0.0e+00 | 0.0e+00 | 0.0e+00 | 0.0e+00 | 0.0e+00 | (2nd order: 4.4) |
| default | HS92 | rest-main | 24 | on | saddle S | 0.0e+00 | 0.0e+00 | 0.0e+00 | 0.0e+00 | 0.0e+00 | 0.0e+00 | 0.0e+00 | (2nd order: 4.4) |
| default | HS92 | rest-main | 25 | on | saddle S | 0.0e+00 | 0.0e+00 | 1.1e-16 | 0.0e+00 | 0.0e+00 | 0.0e+00 | 0.0e+00 | (2nd order: 4.4) |
| default | STEENBRB | main | 71 | base+on | saddle S | 4.1e-18 | 5.5e-17 | 8.9e-17 | 4.6e-26 | 0.0e+00 | 0.0e+00 | 4.6e-26 | (2nd order: 4.4) |
| sqp-qn | CRESC50 | soc | 88 | base+on | band F | 7.6e-13 | 2.6e-11 | 5.1e-05 | 5.1e-05 | -0.0e+00 | 6.5e-13 | 2.8e-07 | S |
| sqp-qn | CRESC50 | soc | 97 | base+on | band F | 5.9e-13 | 2.4e-11 | 2.0e-05 | 2.0e-05 | -0.0e+00 | 6.6e-13 | 4.1e-07 | S |
| sqp-qn | CRESC50 | soc | 108 | base+on | band F | 1.8e-13 | 2.5e-11 | 1.3e-04 | 1.3e-04 | -0.0e+00 | 7.4e-13 | 3.1e-07 | S |
| sqp-qn | CRESC50 | soc | 141 | base+on | band F | 4.5e-13 | 5.1e-12 | 4.4e-05 | 4.4e-05 | -0.0e+00 | 1.3e-13 | 3.9e-08 | S |
| sqp-qn | CRESC50 | main | 153 | base+on | band F | 2.9e-14 | 5.3e-13 | 2.2e-03 | 2.2e-03 | -0.0e+00 | 1.6e-14 | 9.4e-07 | S |
| sqp-qn | CRESC50 | soc | 162 | base+on | band F | 4.2e-14 | 3.1e-13 | 3.6e-04 | 3.6e-04 | -0.0e+00 | 9.6e-15 | 7.7e-07 | S |
| sqp-qn | HS84 | main | 3 | base+on | band F | 0.0e+00 | 0.0e+00 | 5.4e-14 | 5.3e-14 | -0.0e+00 | 1.3e-06 | 5.3e-14 | C |
| sqp-qn | HS84 | main | 4 | base | band F | 0.0e+00 | 0.0e+00 | 1.1e-11 | 1.1e-11 | -0.0e+00 | 6.6e-05 | 1.1e-11 | C |
| sqp-qn | HS84 | main | 5 | base | band F | 0.0e+00 | 0.0e+00 | 1.1e-11 | 1.1e-11 | -0.0e+00 | 1.3e-05 | 1.1e-11 | C |
| sqp-qn | HS84 | main | 6 | base+on | band F | 0.0e+00 | 0.0e+00 | 1.1e-11 | 1.1e-11 | -0.0e+00 | 2.6e-06 | 1.1e-11 | C |
| sqp-qn | LAUNCH | main | 10 | base+on | band F | 9.5e-18 | 1.4e-13 | 2.7e-07 | 7.1e-07 | -0.0e+00 | 1.2e-17 | 1.0e-07 | S |
| sqp-qn | SAWPATH | rest-main | 2 | on | band F | 0.0e+00 | 1.4e-13 | 3.6e-21 | 0.0e+00 | 9.6e-10 | 0.0e+00 | 1.0e-08 | NONE |

**Mechanisms (route read from the traces):**

| group | rows | certification route | what the gate missed |
|---|---|---|---|
| CRESC50 FALSE_OPT and band | 11 FO + 6 band (base) | ZERO MOTION on every base row (`p_inf` 3e-13..1e-9 <= step_tol) | stationarity is never read on that disjunct. The walk's own `stat_free / S_walk` at the certifying pass was 4.7e-5..6.6e-3 (trace), the terminal polish was rejected, and the export stands. The face (m68): 5 working rows in R^6, one degree of freedom, reduced curvature about 1e4. |
| CRESC50 on-arm (5 rows) | | the one-step fallback's adopted walk (`one_step_fallback_verdicts` = 1); the trace records the first walk only | the same missing reading (inferred) |
| LEWISPOL, ALLINITC, MSS2, STEENBRG | 11 FO | zero motion, then the gray exit (`optimal_row_gray_exits` = 1 in every trace) | the row contract defers (gray returns, at most 16, each only while the previous one added a member), then certifies the row past 1x. The structural margin (10 x row_tolerance, footprint capped at 1e-6 s_j) cannot see 7.7e-6. |
| HS84 bands | 4 base, 2 on | zero motion | a working inequality priced at lambda = 19 sits 1.3e-5 absolute inside its row. The one-sided row read and the absence of a complementarity read let it through. |
| LAUNCH band | 1 | zero motion | stationarity 2.7e-7 (S) |
| saddles | 5 base, 7 on | zero motion; every solve logged kSuspect verdicts (2-12) | the suspect-stall gate certifies on first-order evidence; nothing second-order is read |

**False-refusal mechanisms among correct optima (the 25 traced):**
- BRITGAS and SPANHYD: the stationary disjunct, export not snapped. Pinned z is priced at
  `eqp.x`, so pinned-column residual `(Hp)_i` with `p_inf` up to 7. The bound re-price removes
  it: at 1e-9, base refusals fall from 12 to 7 and on refusals from 13 to 4 (2.5).
- CRESC50 soc 184/207/241 and YORKNET: zero motion with stationarity 3e-9..8.5e-4. The x is
  KKT to 1e-6 (judge) but not to 1e-8: correct by the judge's tolerance, not by the walk's.

### 2.3 The regularization's footprint, measured

What the regularization leaves in correct optima, read past rounding on the exported pair:

| reading | p50 | p90 | p99 | p99.9 | max |
|---|---|---|---|---|---|
| P | 0 | 7e-15 | 7.2e-10 | 2.0e-7 | 5.8e-7 |
| S, export, walk scale | 4e-17 | 2e-15 | 5.1e-10 | 1.5e-5 | 8.5e-4 |
| S after re-price | 3e-17 | 2e-15 | 4.5e-10 | 4.5e-9 | 8.5e-4 |
| D after re-price | | | 5e-13 | 7.3e-10 | 1.9e-7 |
| C | | | 1e-13 | 5.2e-10 | 5.2e-7 |
| x-only stationarity (judge, best multipliers) | | | 4.9e-10 | 5.4e-9 | 6.9e-7 |

- **Rows.** The `mu |lambda|` footprint the row tests excuse is the P tail: 42 correct optima
  read P > 1e-8 and 14 read P > 1e-7.
- **Signs.** The sign tail is the regularized multipliers' own.
- **The polish.** It removes most of the footprint where it is adopted. It is rejected wherever
  its acceptance heuristics or the row contract say no (every CRESC50 row above).

### 2.4 Nonconvex claims

| class (base / on) | read | weakly active member | strongly-active null space not PD |
|---|---|---|---|
| correct | 1040 / 1149 | 401 / 490 | 37 / 59 |
| saddle | 5 / 7 | 1 / 1 | 5 / 7 |
| FALSE_OPT | 5 / 4 | 0 / 0 | 0 / 0 |

Read with n <= 1500 and a dense eigensolve; strongly active means multiplier > 1e-8 of its local
scale.

- **The sufficient test.** PD on the null space of the strongly active constraints (the test SQIC
  and qpOASES name) would catch every saddle. It would also refuse 37 and 59 correct local optima,
  where the judge's necessary test (all active constraints, weakly active included) passes:
  weak minimizers whose critical-cone condition the sufficient test cannot see.
- **What the walk has instead.** Its own read is the inertia of the WORKING face. The saddles got
  through on kSuspect verdicts.

### 2.5 Trade-off curves (refusals per threshold; the whole grid is in `curves-base2.md` and `combo.md`)

Each cell gives FALSE_OPT caught (base / on), then band caught (base / on), then correct optima
REFUSED (base / on, out of 4689 / 4896). The saddle column is 0 for every first-order test.

| reading | 1e-10 | 1e-9 | 1e-8 | 1e-7 | 1e-6 |
|---|---|---|---|---|---|
| P (rows, bounds) | 11/22, 0/9; 0, 0; **86/90** | 11, 0; 0, 0; **47/42** | 11, 0; 0, 0; **23/19** | 11, 0; 0, 0; **4/10** | 10, 0; 0, 0; **0/0** |
| S export, data scale | 21, 9; 7, 7; **64/76** | 21, 9; 7, 7; **14/18** | 19, 9; 7, 7; **7/11** | 17, 9; 7, 7; **6/9** | 15, 9; 6, 6; **5/7** |
| S* re-priced, walk scale | 21, 9; 7, 7; **60/69** | 21, 9; 7, 7; **7/4** | 19, 9; 7, 7; **5/4** | 17, 9; 7, 6; **4/4** | 15, 9; 6, 6; **3/3** |
| S* componentwise, largest term | 21, 9; 7, 7; **122/151** | 21, 9; 7, 7; **98/117** | 21, 9; 7, 7; **78/87** | 21, 9; 7, 7; **60/63** | 21, 9; 7, 7; **51/56** |
| S* Oettli-Prager | 21, 9; 7, 7; **103/123** | 21, 9; 7, 7; **84/95** | 21, 9; 7, 7; **66/67** | 19, 8; 7, 7; **48/44** | 17, 6; 2, 2; **36/37** |
| D* (data scale) | 0, 0; 0, 1; **21/36** | 0, 0; 0, 0; **1/3** | 0, 0; 0, 0; **1/1** | 0, 0; 0, 0; **1/1** | 0, 0; 0, 0; **0/0** |
| C* | 0, 0; 4, 2; **9/9** | 0, 0; 4, 2; **4/5** | 0, 0; 4, 2; **2/3** | 0, 0; 4, 2; **1/1** | 0, 0; 4, 2; **0/0** |
| data half as designed (fixed thresholds) | FO 22/22, 9/9; band 7/11, 7/10; **CO 177/211** | | | | |

Combined (P, S* walk scale, D*, C*), refusing on any:

| tau_P | tau_S = tau_D | tau_C | FO caught | band caught | CO refused base [Ad/Aq/B] | CO refused on | reasons (both arms) |
|---|---|---|---|---|---|---|---|
| 1e-9 | 1e-9 | 1e-9 | 22/22, 9/9 | 11/11, 9/10 | 56 [17/38/1] | 52 [25/24/3] | P 89, S 11, D 4, C 9 |
| 1e-8 | 1e-9 | 1e-8 | 22/22, 9/9 | 11/11, 9/10 | 31 [6/24/1] | 28 [14/11/3] | P 42, S 11, D 4, C 5 |
| **1e-8** | **1e-8** | **1e-7** | **22/22, 9/9** | **11/11, 9/10** | **28 [6/21/1]** | **24 [14/9/1]** | P 42, S 9, D 2, C 2 |
| 1e-7 | 1e-8 | 1e-7 | 22/22, 9/9 | 11/11, 9/10 | 9 [4/4/1] | 15 [10/4/1] | P 14, S 9, D 2, C 2 |

What the curves say:

1. **Stationarity on the export, normwise, is the decisive reading.**
   - It alone catches 21/22 and 9/9 at every tau up to 1e-8. The 22nd, ALLINITC, is P's.
   - Its cost falls by about an order of magnitude between 1e-10 and 1e-9, the walk's own
     `opt_tol`. Below that it refuses the rounding-level residual of correct exits.
   - The bound re-price halves its cost or better (walk scale at 1e-9: 12/13 down to 7/4) at no
     cost in catches.
2. **The componentwise forms do not separate.**
   - The largest-term form and the Oettli-Prager form catch the same false optima as the normwise
     form, and refuse 10-30x more correct ones.
   - The reason: the correct optima's residuals sit on components whose own terms are tiny
     against the rest of the gradient. The largest offenders are CRESC4's elastic rung and
     SPANHYD's 1e8 penalty columns.
   - The SQP-level guard is componentwise because scaling can crush a component. The QP's
     certificate is read in the QP's own units, where that is not the failure observed.
3. **P is the costliest reading at tight tau.** Its refusals are the footprint tail (2.3).
4. **C is cheap and alone catches HS84.**
5. **D catches nothing here, at about one correct refusal from 1e-9 up.** It is kept because the
   sign half exists for adopted polishes (RDV-5) and costs nothing.
6. **The existing data half, enforced as designed, refuses 6-9x more correct optima** than the
   recommendation for fewer band catches. The difference is its slack reading (C568) and its
   product. Enforcing it as it stands (the review's "minimal fix") is NOT recommended.

## 3. Prior art (papers, user guides and official documentation; no SNOPT/SQOPT/QPOPT source, no qpOASES/QPALM/PIQP source)

Read for facts, never copied. Items that could not be confirmed from an accessible primary source
are marked unverified.

- **SQOPT 7 user's guide** (Gill, Murray, Saunders; sections 2.2, 4.6, 5.5).
  - *Conditions.* Optimal when the reduced costs `d_j = g_j - pi'a_j` of ALL nonbasic columns of
    `(A -I)` have the right sign and the superbasic reduced gradient is near zero:
    `d_j/||pi|| >= -t` at a lower bound, `<= t` at an upper bound, `|d_j|/||pi|| <= t` for
    superbasics.
  - *Scaling.* `||pi|| = max(sigma/sqrt(m), 1)`, `sigma = sum |pi_i|`. Partial price 1 for QP:
    every column is priced, not only a working set.
  - *Feasibility.* Absolute per variable and slack, default 1e-6, in the scaled problem when
    scaling is on.
  - *On failure.* Exit 4 "weak QP minimizer" (reduced Hessian singular or very small multipliers).
    The unscaled max primal and dual infeasibilities are printed, with the advice to tighten the
    tolerances or turn scaling off. No distinct "unscaled infeasible" status was found.
- **SNOPT 7 user's guide and paper** (Gill, Murray, Saunders, *SIAM Rev.* 47 (2005) section 2.11,
  eq. 2.9; guide section 7, eqs. 7.1-7.2).
  - *Optimality.* Complementarity-weighted reduced cost `max_j Comp_j/||pi|| <= tau_D`, with
    `Comp_j = d_j min(x_j - l_j, 1)`.
  - *Feasibility.* Rows by `max viol/||x||`. Both default to 1e-6, both on the scaled problem.
  - *On failure.* INFO 3 "requested accuracy could not be achieved". (Already recorded in
    `docs/notes/2026-12-caller-stationarity-guard.md`.)
- **SQIC** (Gill and Wong, *Math. Prog. Comp.* 7 (2015) 71-112, section 7.1 eq. 7.2; Results
  2.1/2.2).
  - *Conditions.* Correct reduced-KKT inertia; `max_B |z_i| <= eps_opt ||pi||inf`; nonbasic sign
    conditions. eps_opt = eps_fea = 1e-6.
  - *Refinement.* One refinement step when the conditioning estimate is past 1e9 and the residual
    exceeds `eps_M^0.8 cond`.
  - *Reset.* An EXPAND reset is re-run at an apparently optimal point (at most twice); non-trivial
    adjustments resume the iterations.
  - *Second order.* The termination labels a point a "likely weak minimizer" or a "dead point".
    Verifying the critical-cone condition at a point with zero multipliers is NP-hard (Murty and
    Kabadi; Pardalos and Vavasis). The tractable checks are positive semidefinite on the null space
    of ALL active rows (necessary) and positive definite on the null space of the STRONGLY active
    rows (sufficient).
- **qpOASES** (Ferreau et al., *Math. Prog. Comp.* 6 (2014) sections 3.4-3.7, 6.1, 6.2; user's
  manual 3.1, section 5.9.1).
  - *Termination.* A homotopy-distance test, i.e. a backward error in data space, not a KKT
    residual test.
  - *Drift correction.* Every iteration clips signs and bounds and redefines g so the iterate is
    exactly optimal for perturbed data.
  - *Refinement.* 0-2 iterative refinement steps.
  - *After the solve.* `getKktViolation` reports stationarity, feasibility and complementarity a
    posteriori; it is not part of termination.
  - *Nonconvex.* Second-order sufficiency is checked a posteriori on the strongly active set
    (`|y| > 1e-8`), and only "critical points" are claimed. Its benchmark judge recomputes
    stationarity, feasibility and complementarity on the original data (<= 1e-4).
- **OSQP** (Stellato et al., *Math. Prog. Comp.* 12 (2020), sections 3.4, 4, 5.1; eqs. 26-31).
  - *Termination.*
    `||Ax - z||inf <= eps_abs + eps_rel max(||Ax||, ||z||)` and
    `||Px + q + A'y||inf <= eps_abs + eps_rel max(||Px||, ||A'y||, ||q||)`, evaluated on the
    UNSCALED problem by default (`scaled_termination = false`). Complementarity holds by
    construction.
  - *Polish.* Guesses the active set from the signs of y, solves the reduced KKT with a delta of
    about 1e-6 quasi-definite regularization, refines (`polish_refine_iter = 3`) against the
    UNREGULARIZED KKT matrix, and keeps the polished point only when it passes; otherwise the ADMM
    point stands and `status_polish` says so. The exact acceptance rule is unverified.
  - *On failure.* `SOLVED_INACCURATE` at 10x the tolerances.
- **HiGHS** (official docs: options, the KKT page).
  - *Tolerances.* Primal and dual feasibility and residual tolerances of 1e-7 (`kkt_tolerance`
    overrides them all); the QP solver regularizes the Hessian by `qp_regularization_value` 1e-7.
  - *On failure.* The IPM and PDLP solutions are re-tested on relative norms restricted to the
    defining components, and "Optimal" is downgraded to "Unknown" when the stricter test fails. The
    simplex driver analyses the unscaled solution and tightens the scaled tolerances when it fails
    (a comment in MIT-licensed source). Whether the active-set QP solver does the same is
    unverified.
- **ProxQP** (Bambade et al., RSS 2022 section II-A; proxsuite docs) and **PIQP** (Schwan et al.,
  arXiv 2304.00290 section III-B eq. 13; paper only).
  - *Both* are proximal methods, and both certify on the ORIGINAL, unregularized residuals (primal,
    dual, and a duality gap); the proximal terms appear only in inner-subproblem tests. ProxQP
    applies iterative refinement (10 steps, refactorize past 1e-6). PIQP perturbs the
    regularization and refactorizes rather than refining.
  - *ProxQP specifics.* The gap test is optional (`check_duality_gap`):
    `|x'Hx + g'x + b'y + u'[z]+ + l'[z]-| <= eps_gap_abs + eps_gap_rel max(terms)`.
  - *PIQP specifics.* The gap test is part of termination, and the paper states that leaving it
    out yields inaccurate Maros-Meszaros solutions.
- **QPALM** (Hermans, Themelis, Patrinos, arXiv 2010.02653 section 5.4.1, eqs. 5.3-5.4; paper
  only).
  - *Termination.* On the unscaled residuals of the original problem; the proximal term is only in
    the inner test. eps_a = eps_r = 1e-4.
  - *Nonconvex.* First order only; dead points are reported a posteriori.
- **Friedlander and Orban** (*Math. Prog. Comp.* 4 (2012) section 7). An "exact" primal-dual
  regularization: the termination is on original-problem residuals normalized by
  `1 + ||c|| + ||A||_F + ||Q||_F` (and `|c'x|` for the gap). Too-small regularization is raised by
  100x, with an abort after 5 failures.
- **IPOPT** (Wachter and Biegler, *Math. Prog.* 106 (2006) section 3.10).
  - *Refinement* runs against the PERTURBED system. A large residual raises the pivot tolerance.
  - *Termination* is on the scaled error `E_0 <= tol` and also on the unscaled `dual_inf_tol`,
    `constr_viol_tol` and `compl_inf_tol`.
- **Gill, Saunders and Shinnerl** (SIMAX 17 (1996) section 6). One refinement step against the
  same quasidefinite K; if that fails, the factors are declared unreliable and the pivot tolerance
  is raised.
- **Commercial.**
  - *Gurobi:* absolute FeasibilityTol and OptimalityTol of 1e-6. Solution-quality attributes come
    in unscaled and scaled forms (ConstrVio, DualVio, ComplVio, ...). Statuses OPTIMAL / SUBOPTIMAL
    / NUMERIC.
  - *CPLEX:* status 5 `CPX_STAT_OPTIMAL_INFEAS`, "optimal solution is available, but with
    infeasibilities after unscaling".
  - *MOSEK:* relative primal, dual and gap tests at 1e-8 for QO; on a stall it re-tests at 1000x
    (`NEAR_REL`) and otherwise reports UNKNOWN.
- **Test-set conventions.**
  - *Maros-Meszaros* (1999): reference objectives; no stopping convention could be confirmed in
    the sources reached (unverified).
  - *qpbenchmark* (Apache-2.0): a solve counts only if the solver says found AND the primal
    residual, dual residual and duality gap are each below the accuracy level (1e-9 / 1e-6 / 1e-3).
    It reports a separate "correctness rate" for success claims that fail the check. The residual
    formulas were confirmed from the docstrings of the qpsolvers wrapper, which is LGPL. Those
    docstrings were read for their formulas only, and nothing here depends on them beyond the
    statement above.
  - *GALAHAD* (docs): CQP tests each component against `max(stop_abs, stop_rel x typical value)`
    for primal, dual and complementarity. QPA claims a weak second-order critical point for
    indefinite H.

**What this says for hven.**

1. Every proximal or regularized method surveyed certifies on the ORIGINAL problem's residuals, and
   none on the regularized system's. The walk's exit is the exception.
2. Active-set codes price ALL nonbasics at termination, not only the members of a working set.
3. A gap or complementarity test is needed: residual-only certificates pass bad answers (PIQP;
   qpbenchmark's correctness rate).
4. On failure, the surveyed solvers do one of three things:
   - refine against the unregularized system and keep the result only if it passes (OSQP polish);
   - resume iterating (SQIC's EXPAND reset at the optimal point);
   - downgrade to a distinct status (OSQP `SOLVED_INACCURATE`, CPLEX `OPTIMAL_INFEAS`, Gurobi
     `SUBOPTIMAL`, HiGHS `Unknown`, MOSEK `UNKNOWN`).

   None reports "optimal" on a failed check.
5. For nonconvex QPs, the established methods certify first order plus a reduced-Hessian test.
   They label a weak minimizer or a dead point rather than claim a local minimizer. Positive
   definite on the null space of the strongly active rows is the standard tractable sufficient
   test (SQIC Result 2.2; qpOASES section 6.2).

## 4. Design (recommendation; for the ruling, not implemented)

### 4.1 The certificate

There is one free function, `detail::terminal_certificate(qp, ws, x, lambda_e, lambda_i, z, opts,
cap)`, returning `TerminalCertificate {bool holds; QpCertificateRefusal reason; readings}`.

**Inputs.**
- The EFFECTIVE QP: trust region folded into the box, QPD-P perturbation already restored.
- The point and multipliers about to be exported. z is taken BEFORE the trust-region clearing,
  so the window's duals are read like any other bound's.
- The working set is read for one thing only: which columns are pinned.

**Cost.** One `Hx`, one `Ae'lambda_e`, one `Ai'lambda_i`, one `Ae x`, one `Ai x`, and their
absolute-value twins for the rounding floors: O(nnz(H) + nnz(A) + n), with no solve.

**Step 0, the bound re-price (free).** On every pinned column, z_i is recomputed AT THE
EXPORTED x: `z_i = (Hx + g + Ae'le + Ai'li)_i`. Today `price()` evaluates z at the pass's EQP
answer, while the stationary disjunct exports the un-snapped iterate (section 2.2). This step
removes that mismatch by construction, and moves nothing else.

**The conditions.** Every row and every bound is read, nothing is excused by the regularization
footprint, and everything is in the QP's own (engine) units. The conditions are read in this order,
and the first one that fails names the reason. `u = eps/2`. `fl` is each quantity's own rounding
floor:
- rows: `(nnz_j + 1) u (|a_j||x| + |b_j|)`;
- stationarity: `c_i u m_i`, where `m_i` sums the magnitudes of the terms of `r_i` (Higham section
  3.1; the floor `certificate_reading` already uses).
  **Bounded at tolerance level (v0.2.1, section 10):** the floor bounds the error of the
  DOUBLE evaluation, and `m_i` grows with the multipliers: multipliers of 1e70 on near-dependent
  equality rows (MSS1, quasi-Newton mode) made it 8e20 against a residual of 1.8e19, so a point
  0.96 of the data scale off stationarity held. A column now holds iff
  `R_i <= tau_S s + min(fl_i, tau_S s)`, where `R_i = |r_i|` computed in double when
  `fl_i <= tau_S s`, and the EXACT residual of the returned point and multipliers (an integer
  long accumulator, rounded once) when `fl_i > tau_S s`; every certified column's true residual is
  then within `3 tau_S s`. When a stationarity failure comes from such a column, the certificate
  is read once more on least-squares multipliers fitted at the same point and working set
  (`detail::certificate_multiplier_fit`), which are exported if they hold.

| # | condition | reading | pass iff |
|---|---|---|---|
| P | primal, every equality row (two-sided), inequality row (one-sided) and bound | `max(0, v_j - fl_j) / s_j`, `s_j = max(1,|b_j|,||a_j||_1||x||inf)` | `<= tau_P` |
| H | the SQP's row-accuracy cap, when one is handed in | `h_lin = sum |Ae x - be| + sum (Ai x - bi)+` over ALL rows; floor as `row_accuracy_reading` | `<= max(cap, floor)` |
| D | dual signs: `lambda_i >= 0` on every row; z of the right sign FOR THE SIDE x IS ON (nearest finite bound; a fixed column is unsigned) | worst wrong-signed magnitude / the data scale (below) | `<= tau_D` |
| S | stationarity, on every column (pinned columns read 0 after step 0) | `max_i max(0, R_i - min(fl_i, tau_S s)) / s` (v0.2.1: `R_i` exact where `fl_i > tau_S s`) | `<= tau_S` |
| C | complementarity | `sum_j lambda_j+ (b_j - a_j x)+ + sum_i |z_i| dist_i` over `max(1, |f(x)|)`: the objective the slack priced rows hide | `<= tau_C` |
| 2 | second order (only when H is not structurally convex, `hessian_is_nonneg_diagonal` false, and `hessian_known_convex` unset) | the verdict that classified the point | a TRUSTED `kOk`; see 4.4 |

The scale choices are in 4.2 and are set from the measured curves of section 2.

### 4.2 Tolerances, and their relation to the caller's options and to the SQP

**The scales.**

| reading | scale |
|---|---|
| P | the row scale every row test of the walk already uses: `s_j = max(1, |b_j|, ||a_j||_1 ||x||inf)`; for a bound, `max(1, |bound|, ||x||inf)` |
| S | `S_walk = max(1, ||g||inf, ||Hx||inf, ||Ae'le||inf, ||Ai'li||inf)`, the walk's own `free_block_stationarity` scale, now over every column. The data-only scale (multiplier terms left out) costs 1-3 more refusals at each tau (2.5) for no extra catch; it is the safer choice against a huge multiplier hiding a residual. **Offered as the alternative for the ruling.** |
| D | `S_data = max(1, ||g||inf, ||Hx||inf)` (normwise; as measured in 2.5). The local-scale form refuses about 25x more for no catch. |
| C | `max(1, |f(x)|)`, the judge's objective normalization and the duality-gap form ProxQP and PIQP use |

**The tolerances, tied to the options the caller sets.**

| | value | at the QP defaults |
|---|---|---|
| `tau_P` | `kCertP x feasibility_tol`, `kCertP = 10` | 1e-8 |
| `tau_S = tau_D` | `kCertS x optimality_tol`, `kCertS = 10` | 1e-8 |
| `tau_C` | `kCertC x feasibility_tol`, `kCertC = 100` | 1e-7 |

The factors are not new:
- 10 is the classifier's structural margin, and the data half's row and stationarity factors.
- 100 is the polish's complementarity factor (`kTerminalPolishComplFactor`).

They measure, against the curve:
- `tau_S` = 1e-8 is the knee: below 1e-9 rounding-level exits are refused, and above 1e-8 the
  false optima start to pass (19/22 at 1e-8 on S alone, with P covering the rest).
- `tau_C` = 1e-7 still catches every HS84 band (gap >= 1.3e-6) and refuses 1 and 1.
- `tau_P` = 10 `feas_tol` is the choice that **puts the "past 1x" contract back into the
  certificate without the footprint excuse**. It refuses 42 correct optima (both arms, before
  repair), where 100 `feas_tol` refuses 14. Both catch every false optimum, because the
  primal-only false optima are at >= 1.3e-7. **This is the main choice for the ruling.**
  Recommended: 10 `feas_tol` with the repair rung first, and measured (section 6). Fall back to
  100 `feas_tol` if the repair recovers too few.

**The relation to the SQP (the SQP's test is never looser than what the QP certifies).**

- **Units.** The SQP hands the walk `feasibility_tol = optimality_tol = 1e-9` in engine units, 3
  decades under its own `common.optimality_tol = 1e-6` (`common_options.h`). It measures its own
  KKT in the same engine units (`measure_kkt`), and adds the caller-unit componentwise guard
  (`docs/notes/2026-12-caller-stationarity-guard.md`).
- **The QP certifies more than the SQP needs.** A certified step's subproblem stationarity
  `<= 1e-8 S_walk` and rows `<= 1e-8 s_j` hold in the units the SQP measures in, two decades
  inside the SQP's test. The certificate reads rows and stationarity normwise over global scales,
  which is no looser than the SQP's engine test at the same point. That comparison is inferred
  from the two definitions, not measured. So the SQP can never accept a point on a measure the QP
  did not establish more tightly. The invariant to keep:
  `kCertS x qp.optimality_tol <= sqp.optimality_tol / 10` and
  `kCertP x qp.feasibility_tol <= sqp.feasibility_tol / 10`. At the defaults (SQP 1e-6 and 1e-6;
  QP 1e-9 and 1e-9) both sides are 1e-8 against 1e-7, so it holds with one decade to spare. An options validator can check it once at construction.
- **The row-accuracy cap.** Under the exact-step options the SQP hands `kappa h_k`. The
  certificate's H reading enforces it over ALL rows, and it is a refusal (`kRowAccuracyCap`),
  not a polish trigger.
  - The floor stays `row_accuracy_reading`'s rounding level, so `h_k = 0` is still read as the
    floor.
  - For elastic rungs, whose rows carry their slacks, the cap is read over the rung's own
    (augmented) rows. Their residual is then the elastic QP's, not the parent's `h_lin`. Whether
    the SQP should hand a rung a cap at all is a separate ruling; the review asked that its
    semantics be stated, and this is that statement.

### 4.3 What the walk does when the certificate fails

The ladder is bounded and taken in this order. At every rung the certificate is the only
acceptance test: a rung that does not make it hold leaves the incumbent in place.

1. **Step 0, the bound re-price.** Always taken; free.
2. **The unregularized face re-solve.** This is today's terminal polish stage 2: the final face
   with mu = 0, delta backed out, `kTerminalPolishSteps` refinements against the UNREGULARIZED
   system. Its candidate is adopted iff THE CERTIFICATE HOLDS on it. The present 4x
   no-worse / strictly-better acceptance stays only as a tie-break between two candidates that
   both hold. Cost: one factorization of a matrix the walk has already factorized once with
   mu > 0 (`terminal_polish_solves`, outside `factorizations`, as today), once per exit, at
   most `kCertificateResolveBudget` = 2 per solve. Today's polish already runs at every exit
   it opens on.
   Optional sub-rung, for a refusal on S or D only: at the fixed x, the multipliers re-solved by
   least squares on the working set, reusing the same factor (one solve). This recovers a correct
   x whose prices alone are wrong (the CO-fix column).
3. **The certificate return.** When the failing condition NAMES a constraint, the walk acts on it
   and resumes the loop once:
   - a wrong-signed multiplier: release it (an ordinary drop);
   - a violated non-working row, or a working inequality priced while slack (C): add or release
     it;
   - a gray row (P past `tau_P` but inside the structural margin): take the ordinary step, as the
     KOPT-1X returns do now.

   Gray rows keep today's returns (`kGrayReturnBudget` = 16, each only while the previous one
   added a member; YORKNET qp5 needs 8). The D and C returns get their own
   `kCertificateReturnBudget` = 2 per solve, under the same progress rule. A failure of S alone
   names no constraint, so it takes no return: a zero-motion point cannot be stepped off (2.2).
4. **An honest refusal.** The status is `kNumericalError` with
   `QpSolution::certificate_refusal = reason` (a new field; the multipliers are cleared as for
   every kNumericalError), and the matching counter.

### 4.4 Second order

- **What kOptimal claims.** On a QP whose H is not structurally convex it claims: a first-order
  KKT point (4.1), with the reduced Hessian positive definite on the working face's null space,
  read off a TRUSTED inertia.
- **A kSuspect verdict.** Today a kSuspect verdict certifies on the stationarity re-read alone;
  every saddle solve in the corpora logged kSuspect verdicts (section 2.2; that the deciding verdict
  was one is inferred). Under this design it gets ONE inertia
  re-read: a fresh factorization of the final face, with the existing `reread_wrong_inertia`
  machinery. If that does not read kOk, the refusal is `kSecondOrderUnverified`.
- **Weakly active members.** A working member whose multiplier is below `tau_D` of its scale makes
  the working face's null space smaller than the critical cone. The zero-multiplier probe already
  tests single releases. Beyond that the certificate claims nothing more: SQIC and qpOASES label
  such a point a weak minimizer, and verifying the cone is NP-hard. It is REPORTED, as a counter
  `certificate_weakly_active` and a flag on the solution, and NOT refused. A refusal here would
  need a copositivity test no solver surveyed makes.
- **Convex QPs.** On a structurally convex H, or `hessian_known_convex`, nothing second-order is
  read.

### 4.5 Reasons the SQP routes on (subsuming the gray refusal, S7)

`enum class QpCertificateRefusal { kNone, kRowStructural, kRowGray, kBound, kRowAccuracyCap,
kSign, kStationarity, kComplementarity, kSecondOrderUnverified }`, carried on `QpSolution`. One
counter per reason, plus `certificate_reads`, `certificate_reprices`,
`certificate_resolve_adoptions`, `certificate_returns`, `certificate_weakly_active`.

| reason | meaning | SQP routing (proposal) | `qp_failure_step` offered? |
|---|---|---|---|
| kRowStructural | a row violated past the structural margin, no verified Farkas certificate (today's `certificate_row_refusals`) | elastic, as today | no |
| kRowGray | a row past `tau_P` but inside the structural margin: NOT evidence of infeasibility | retry ladder (shrink / reseed), NOT elastic; this is the S7 fix | no (the step is not in the linearized feasible set to `tau_P`) |
| kBound | x off its box (today's `certificate_bound_refusals`) | as today | no |
| kRowAccuracyCap | `h_lin` over the SQP's cap | the inexact-SQP condition failed: shrink the radius (the step is not a descent direction for h) | no |
| kSign / kComplementarity | a priced constraint is wrong-signed or slack | retry ladder | yes: the point is feasible to `tau_P` |
| kStationarity | x is not stationary to `tau_S` and the re-solve could not repair it | retry ladder; then failure step | yes |
| kSecondOrderUnverified | first-order point; curvature unverified | the SQP's curvature response (regularized restart / QN lift), as for a trusted kWrong | yes |

### 4.6 Where it lives, so every kOptimal passes through one gate

- **In the walk.** `terminal_certificate_gate` (`walk_engine.cpp:4069`) becomes the complete
  certificate: the bound and sign halves are absorbed, the row contract becomes P, and S, C, H
  and the second-order clause are added. It stays the walk's single kOptimal site (`:2223`),
  after the polish and the reverts, as now.
- **The zero-motion disjunct.** It remains an observation that allows the snap, and NEVER a
  certificate.
- **`run_with_fallback`.** It adopts only a `run()` whose kOptimal already passed the gate.
  Add an assertion, and a counter of gate passes per public solve.
- **`refine_on_face`.** It calls the same function before returning `true`. It is the second
  producer, today without a sign read.
- **The SQP.** It does not re-implement the certificate. It routes on `certificate_refusal`.
- **The stationarity witness.** It stays a reading.

### 4.7 Why it cannot loop

- The certificate is a pure function of the exported quantities.
- Step 0 is idempotent.
- Rung 2 runs at most `kCertificateResolveBudget` = 2 times per solve and ends in an adoption
  or a refusal.
- Rung 3 resumes the loop at most `kGrayReturnBudget` + `kCertificateReturnBudget` times per
  solve, each time only after a working-set change. The resumed walk keeps its own minor cap and
  termination argument. The Lean statement is per walk and unaffected: a return is a working-set
  change followed by ordinary passes, the shape the gray return already has.
- After the budget, the next failed certificate refuses.

So a solve meets at most 1 + `kGrayReturnBudget` + `kCertificateReturnBudget` certificate
reads that fail. The added work per solve is at most:
- that many O(nnz) readings, and
- `kCertificateResolveBudget` = 2 unregularized factorizations, plus at most 2 refinement solves
  each.

The fallback walk (option-on) is a second walk with its own budget. Its composite is bounded by
two walks, as section 17.6 of the degenerate-faces note states. Finding B3's shared minor budget
is a separate fix.

## 5. Cost

**Correct answers turned into refusals.** From the curve (2.5), at the recommended thresholds and
BEFORE the repair rung:

| arm | refused | A default | A sqp-qn | MM | false optima removed | bands removed |
|---|---|---|---|---|---|---|
| default | 28 / 4689 (0.60 %) | 6 | 21 | 1 | 22 | 11 |
| on | 24 / 4896 (0.49 %) | 14 | 9 | 1 | 9 | 9 |

- **By reading:** P 42, S 9, D 2, C 2 (pooled).
- **The P refusals are the repair rung's target.** They are the regularization footprint on a
  correct face, which the unregularized re-solve exists to remove. The x-only readings say a
  multiplier re-solve alone would recover at most 3-4 of the 52: the rest need the point to
  move, not only the prices.
- **What a refusal costs the SQP.** Every refusal becomes an SQP retry rung or a failure step,
  not a lost solve. What it costs at NLP level is what the TRAIN step of section 6 measures.
- **The `tau_P` = 100 `feas_tol` alternative:** 9 and 15 refused.

**Work.** Per would-be kOptimal exit:
- the certificate: O(nnz(H) + nnz(Ae) + nnz(Ai) + n) multiply-adds (two extra mat-vecs and
  their absolute twins over today's gate);
- on a failure only: one unregularized factorization of the final face plus two refinement
  solves (today's polish stage 2), at most twice per solve.

At most 1 + 16 + 2 exits per walk (a gray return costs a step and a read, as today). No new factorization is charged to
`factorizations`.

## 6. Measurement plan (for the implementation round, after the ruling)

1. **Identity before behaviour.**
   - Land the certificate as a READING first: the counters only, with `holds` and `reason`
     recorded and not acted on.
   - Check that the harness passes are QP-by-QP identical to base2 on all three corpora and both
     arms (class, status, minors, factorizations).
   - Check that its offline twin (`cert_eval.py`) and the in-walk reading agree on every optimal
     claim, refusal by refusal. This validates the C++ readings against the Python ones before
     anything acts on them.
2. **Enforce; harness transitions** on A default, A sqp-qn and MM, base and on arms, against
   base2.
   - Tables of class transitions:
     - FALSE_OPTIMAL -> honest_failure or correct;
     - band -> honest or correct;
     - correct -> honest_failure (the cost);
     - saddle -> honest;
     - any -> FALSE_INFEASIBLE.
   - Counters per reason and per repair rung.
   - **Bar:** zero new FALSE_OPTIMAL and zero new FALSE_INFEASIBLE on any corpus or arm. Every
     present false optimum leaves the class. The correct -> refused count is reported against the
     2.5 prediction (28 / 24 before repair), with the repair rung's recoveries separated out.
3. **Second order separately.** Measure the kSuspect re-read on the nonconvex A default QPs:
   saddles caught (expect 5 and 7), correct nonconvex optima refused (unmeasured today: the replay
   does not export the deciding verdict). The replay should also export the final inertia
   verdict so this can be read.
4. **NLP TRAIN** (547 cells, the standing procedure; co-run per CLAUDE.md section 7, counters and
   statuses only), default options, then the exact-step options.
   - Movers are attributed per cell to the reasons that fired.
   - The comparison is against the m8 sweep.
   - A co-run deviation is a candidate until re-run alone.
5. **Then ask whether the exact-step flip's B1 is closed.** The other review blockers (B2 Farkas,
   B3 fallback budget, B5 ledger/dump truth) are separate rounds.

## 7. Verified vs inferred; what was not done

**Verified by running or reading:**
- every readings table above (9649 optimal claims, recomputed offline from dumps and exported
  vectors);
- the certification route of all 89 non-correct or non-stationary claims (traces);
- the single kOptimal site and what each check reads (code);
- the brief's class counts reproduced from base2.

**Inferred:**
- That m8 0fb83b5e9 replays as base2 did. The qp-la-cost change is declared numerically neutral;
  not re-run here.
- The on-arm fallback-adopted CRESC50 routes (the trace records only the first walk).
- That the saddles' deciding verdict was kSuspect: the trace counts per solve.
- That the repair rung recovers the P refusals: its acceptance under the certificate is new, so
  this is unmeasured.
- The routing table's SQP effects.
- The working set in the data-half reproduction is approximated by the nonzero multipliers.

**Not done:**
- no C++ change and no build (the walk is untouched);
- no harness run of a candidate;
- no NLP run;
- the row-accuracy cap's all-rows reading was not measured: the corpus A dumps carry no cap,
  since they were written on the default path;
- `refine_on_face`'s exits were not measured: they are not on the default path or in the
  corpora;
- MM QPs above the size cap, and HOLDOUT, were not read;
- the second-order cost on correct nonconvex optima under the proposed kSuspect re-read was not
  measured (the replay does not export the verdict).

## 8. Stage A (implemented): the certificate as a READING, measured

Branch `qp-terminal-cert`. The rulings of 2026-12-09 decided the note's open choices: stationarity on the
**data-only scale** `max(1, ||g||, ||Hx||)` (not the walk's scale), `tau_P = 10 feasibility_tol` (not
100), the nonconvex claim "KKT point with the reduced Hessian positive semidefinite on the working face"
plus a report of weakly active members (the strongly-active PD test is not adopted), gray and structural
rows as separate reasons. Stage A adds the function and records it; it changes no behaviour. Stage B
(enforcement, repairs, SQP routing) is a separate round.

### 8.1 What landed

- `detail::terminal_certificate` (`include/hven/detail/qp/walk/terminal_certificate.h`,
  `src/qp/walk/terminal_certificate.cpp`): one pure function of the effective QP, the working set's pins,
  the point and multipliers about to be exported, the effective options, the row-accuracy cap and
  whether the deciding inertia verdict was trusted. Readings P (rows beyond rounding, bounds), H (the cap
  over the leading `row_accuracy_eq_rows` equalities and EVERY inequality row), D, S, C, second order, in
  that order; the first failure names the reason (`detail::QpCertificateRefusal`). Inside P a row past
  the walk's structural margin is named first, then a bound, then a gray row.
- **The bound re-price** prices every ACTIVE column at x: pinned in the working set, or sitting exactly
  on a finite bound of the effective box. The second half is a decision made while matching the offline
  evaluator: `cert_eval.py` re-prices every column on a bound, and a first C++ version that re-priced
  only working-set pins disagreed with it on 5 MM claims (QCAPRI both arms, QETAMACR, QSCFXM1, QSCSD6
  on). There a free column sits exactly on its bound with a residual; KKT allows that column a bound
  multiplier of the right sign, and reading its residual as stationarity would refuse a KKT point. The
  reading now prices it, and D reads its sign. **For stage B:** adopting the re-priced z puts a
  multiplier on a column the working set reports `kFree`, which the export invariant forbids; stage B
  must either report such a column at its bound or keep the re-price as a reading on those columns.
- Called at the walk's single kOptimal site (`walk_engine.cpp`, before `status = kOptimal`, with
  `verdict == kOk || convex_overruled` as the trusted flag) and in `refine_on_face` before it returns
  `true`. The reading is exported on `QpSolution::certificate` (a `detail` type; no public API is added),
  counted in eleven `QpCounters` fields `terminal_cert_*` (`docs/counters.md`), and written to the QP
  dump as `tcr=<reason>` on the result line **only for a failed reading** (`docs/qp-dump-format.md`; every
  other dump is byte-identical). The harness replay exports it as `k cert_*` lines.
- Unit tests `tests/qp/test_qp_terminal_certificate.cpp` (19): each check and each reason code on
  hand-built QPs, one per false-optimum mechanism (zero motion on a curved face with CRESC50's scales,
  a gray row inside the footprint, HS84's priced slack row, a saddle under a suspect verdict, bound
  multipliers priced at the EQP answer), the data-only scale against a cancelling 1e8 multiplier pair,
  reason order, NaN, the counter fold, the dump token, and two walk solves (read at every kOptimal exit,
  never read on an infeasible one).

### 8.2 Identity (measured)

Replay binaries built from this branch before the change (`replay-m8`, = m8 0fb83b5e9's code) and after
it (`replay-cand`); both harness arms (`base`, `on`) on all three corpora, co-run per section 7 of
CLAUDE.md (statuses, counters and vectors only). Scripts and rows: `$HVB_DATA/tmp/qp-terminal-cert/a/`
(`pass.sh`, `identity.py`, `runs/{m8,cand}-{Ad,Aq,B}`).

| corpus | result files m8 vs cand | identical outside the new `k cert_*` / `k terminal_cert_*` lines | judged rows identical |
|---|---|---|---|
| A default | 5930 | 5930 | 5930 / 5930 |
| A sqp-qn | 7120 | 7120 | 7120 / 7120 |
| MM | 209 (17 QPs hit the cap in both) | 209 | 226 / 226 |

Every status, minor and factorization count, every exported vector and every judged class is
identical. The m8 binary also replays identically to the farkas-unbounded `base2` passes this note's
diagnosis read (same three tables, 0 differ), which **closes the inference of section 7**: m8 0fb83b5e9
replays as base2 did.

NLP TRAIN 547 (all four labels, co-run, one lane, counters and statuses only), against the qp-la-cost
round's `sweep/adapt` (built from fbb1db6a0, whose library differs from m8 0fb83b5e9 only in comments):
**547 / 547 cells row-identical** outside timing and the pin-SHA field (`$HVB_DATA/tmp/qp-terminal-cert/nlp/`).

### 8.3 Agreement with the offline evaluator (measured)

`cmp_cert.py` runs `cert_eval.evaluate` on the SAME exported vectors as the C++ reading, for every
optimal claim of the candidate passes: **9,649 claims** (the note's population exactly), every one read
in the walk (`cert_read = 1`). Compared: P = `p_rel_beyond`, S = `stat_data_rz`, D = `sign_data_rz`, C =
`gap_rel_rz`, at the ruled tolerances, and the first failing first-order condition in the C++ order.

- **First-order verdict and first reason: 9,649 / 9,649 agree.** No disagreement remains.
- **Values:** equal to 1e-6 relative (or both below 1e-3 of their tolerance) on 9,634; the other 15 are
  stationarity readings between 2e-11 and 5e-10 (20x or more below `tau_S`), equal to 8e-5 relative at
  worst: the beyond-rounding subtraction taken in a different summation order (ACOPP118, ACOPP57,
  ACOPR57).
- The one disagreement found (and resolved by the re-price decision in 8.1) was the working-set-only
  re-price.

### 8.4 What the reading says (measured; nothing acts on it yet)

| arm | class | claims | reading fails [Ad/Aq/MM] | first reason |
|---|---|---|---|---|
| base | correct | 4689 | 52 [30/21/1] | row_gray 23, stationarity 4, complementarity 1, **second_order 24** |
| base | FALSE_OPTIMAL | 22 | 22 | row_gray 11, stationarity 11 |
| base | band | 11 | 11 | stationarity 7, complementarity 4 |
| base | saddle | 5 | 5 | second_order 5 |
| on | correct | 4896 | 53 [43/9/1] | row_gray 19, stationarity 4, complementarity 1, **second_order 29** |
| on | FALSE_OPTIMAL | 9 | 9 | stationarity 9 |
| on | band | 10 | 9 | stationarity 7, complementarity 2 (SAWPATH holds, as predicted) |
| on | saddle | 7 | 7 | second_order 7 |

- **First order reproduces section 2.5's prediction exactly:** 28 / 24 correct optima refused before
  repair (P 42 pooled, all of them GRAY rows, none past the structural margin; S 8; C 2), every false
  optimum and 20 of 21 bands caught.
- **Second order, the quantity section 6 item 3 said was unmeasured:** every one of the 12 saddles is
  decided on an untrusted verdict, as inferred in section 2.2 (now measured at the exit, not per solve).
  So are **24 (base) and 29 (on) correct nonconvex optima** out of 1,492 / 1,618 nonconvex correct claims
  (MESH 11+11, HS92, HS88, SPANHYD, MSS1 and others). Under stage B these get the one inertia re-read;
  how many it confirms is stage B's measurement. Weakly active members are reported on 329 / 408
  correct nonconvex claims and on no saddle.
- No claim reads a sign failure first; the row-accuracy cap is not read on these corpora (their dumps
  carry no cap).
- The full per-claim list: `$HVB_DATA/tmp/qp-terminal-cert/a/classes.txt`; the agreement rows:
  `cmp-{Ad,Aq,B}.tsv`.

### 8.5 Found while implementing (for stage B's ruling)

- **Elastic rungs are handed a cap today.** (Corrected by the stage-B ruling 6: rungs DO receive the
  caller's cap under `converged_refinement` outside restoration, and stage B enforces it there as
  everywhere else it is supplied. The earlier statement that rungs are not handed one was wrong.) The
  code passes the caller's cap to every walk rung
  (`sqp_solver.cpp` `run_elastic_ladder`, `elastic_overrides.row_accuracy_cap`, set by
  `set_row_accuracy` under `converged_refinement` outside restoration), with `row_accuracy_eq_rows` =
  the parent's equality count. Default path unaffected (no cap off the exact-step options). Stage A's H
  reading reads whatever cap arrives; stage B needs the ruling restated against the code.
- The re-price on active-but-not-working columns (8.1) needs an export decision before z is adopted.

## 9. Stage B: enforcement (implemented on branch `qp-terminal-enforce`; STOPPED at criterion b)

Branch `qp-terminal-enforce` from m8 4f1cf3269. Evidence and scripts: `$HVB_DATA/tmp/qp-terminal-cert/b/`
(`README`). **Result: the pre-registered criterion b is NOT met, so the round stopped there, as the
brief requires, before the NLP sweep, the full ctest and the PR.** Everything below is measured unless
marked inferred.

### 9.1 What was built

- **Every kOptimal passes the certificate.** At the walk's single kOptimal site the stage-A reading is
  replaced by `QpEngine::enforce_terminal_certificate`; the zero-motion disjunct and the gray allowance
  still end the iteration but no longer certify. `refine_on_face` returns false on a failed reading.
  `run_with_fallback` asserts that a kOptimal it sees holds.
- **The repairs, bounded (ruling 2).** On a failed reading, in order: (1) for a first-order failure, an
  unregularized face re-solve (at most 2 per solve), adopted iff the certificate's first-order
  conditions hold on the candidate; (2) for an unverified second order, one fresh inertia read of the
  terminal face (one per solve; a bound-eliminated factorization at the pass's own regularization);
  (3) a gray row returns to the walk under `kGrayReturnBudget` (16, shared with the row contract's own
  returns and its progress rule); a sign or complementarity failure releases the member it names (the
  worst wrong-signed working member, or the member hiding the largest complementarity term) under
  `kCertificateReturnBudget` (2); (4) otherwise `kNumericalError`, the reason on
  `QpSolution::certificate` (a `detail` type; **no public enumerator added**). The minor cap binds all of
  it (a return needs `iter + 1 < max_iter`).
- **The re-solve as measured (variant A).** The terminal polish's stage-2 system: dual_mu out of the
  factor, the primal delta kept in it and backed out by `kTerminalPolishSteps` = 2 refinement steps
  against the unregularized face system (strict decrease). Its factorization is charged to
  `terminal_cert_resolves`, not `factorizations`, as the polish's is. A second variant (B: the factor at
  the pass's own regularization, ten refinement steps against the unregularized system -- OSQP's polish,
  ProxQP's refinement) was measured on the criterion-b set only (9.3).
- **Rulings 4 and 5.** A certified exit exports the re-priced z the certificate read. The re-price of a
  free column exactly on a bound now prices it only when its residual exceeds tau_D x the data scale
  (else z = 0 and S reads it, which it passes by construction); a certified such column is reported at
  its bound (`detail::certified_bound_export`, counted in `terminal_cert_bound_exports`). Only the
  caller-facing `bound_state` changes; the hot-start ledger keeps the face K0 was built on. On the three
  corpora **no exit exported such a column** (`terminal_cert_bound_exports` = 0 on every arm): the five
  MM claims of section 8.1 are QCAPRI (now refused, row_gray) and QETAMACR/QSCFXM1/QSCSD6, which
  certify without exporting one (inferred: their on-bound residuals are under the negligible threshold;
  the count is measured, the reason is not). So rule 5's effect on warm starts and on the SQP's
  active-set reading was not exercised by these corpora; the NLP sweep that would exercise it was not run.
- **SQP routing (ruling 7).** A refusal on a structural row, a bound or a sign also counts
  `certificate_row_refusals`, `certificate_bound_refusals` or `certificate_sign_refusals` (the routes
  those counters already drive); every other reason, a gray row included, carries no legacy counter
  and takes the plain kNumericalError path (the retry ladder). No SQP code changed.
- **Counters** (`docs/counters.md`): `terminal_cert_resolves`, `_resolve_adoptions`, `_gray_returns`,
  `_releases`, `_inertia_rereads`, `_inertia_reread_flips`, `_refusals`, `_bound_exports`. The
  certificate also records the re-solve candidate's own reading (`resolve_reason` and its P/S/D/C), which
  the harness replay exports as `k cert_resolve_*`.

### 9.2 Prior art for the repair mechanics

- **SQOPT 7 user's guide** (section 4, "Check frequency"; section 5.5): every k iterations the row
  residual `s - Ax` is computed and, if too large, the basis is refactorized and the basic variables
  recomputed; the "weak QP minimizer" exit (INFO 4) is a success label, and nothing is reported optimal
  on an unmet test. Used: the re-solve of the same face as the first repair.
- **HiGHS** (MIT source read, not copied): the active-set QP solver (`qpsolver/quass.cpp`) declares
  optimal in its pricing loop and re-checks nothing afterwards; its KKT re-check
  (`lp_data/HighsSolutionDebug.cpp`) is debug-only. The simplex driver's unscaled-solution strategy
  (`simplex/HApp.h`, `kSimplexUnscaledSolutionStrategyRefine`) re-solves from the current basis when the
  unscaled solution carries infeasibilities and takes the re-solve's own status. Used: "return to the
  walk" (resume the active-set iteration from the repaired point) rather than a status from the
  failed point.
- **OSQP** (paper section 5.1) and **ProxQP** (RSS 2022): refinement of a regularized factor's answer
  against the unregularized system, kept only if it passes. Used: variant B.
- **qpOASES** (paper sections 3.4-3.7; manual): the KKT violation is read a posteriori; termination is a
  homotopy distance. No re-solve rule taken from it. No qpOASES source was read (LGPL).

### 9.3 Results against the pre-registered criteria

Passes: `runs/enf-{Ad,Aq,B}`, both arms, against the stage-A passes `a/runs/cand-*` (= m8 behaviour,
section 8.2). Co-run per CLAUDE.md section 7; statuses, counters and classes only. Full cell counts
(5930 / 7120 / 226 judged rows), zero error or exception rows.

**a. False optima and false infeasible: MET.** Zero FALSE_OPTIMAL and zero FALSE_INFEASIBLE on all
three corpora and both arms. Every one of the 22 / 9 false optima and the 12 saddles ends
kNumericalError (stationarity: CRESC50; row_gray: LEWISPOL, ALLINITC, MSS2, STEENBRG m59 base;
second_order: the saddles, whose one re-read reads kWrong) or, on the on arm, kIterationLimit after the
fallback walk (4 CRESC50). Bands: 20 of 21 leave the class -- the six HS84 bands become CORRECT optima
(the re-solve or a later exit puts x on the priced row), the CRESC50 and LAUNCH bands end
kNumericalError (stationarity) or kIterationLimit. **SAWPATH rest-main m2 (on arm) still passes the
certificate (D 9.6e-10 < tau_D) and stays a band**, as section 8.4 predicted.

**b. Correct optima refused by the reading, recovered: NOT MET -- base 10 of 28, on 9 of 24** (targets
20 and 17). With variant B's recoveries added where it succeeds and A does not (LEWISPOL elastic, on
arm, 4 QPs), the best of both would be 10 of 28 and 13 of 24 (inferred from the criterion-b set's
replays, not a full pass). The per-QP table, with why each repair failed under each variant, is
`b/btable.md`; in summary:

| group | QPs (base / on) | outcome | why the repair failed |
|---|---|---|---|
| MSS1 main/soc (sqp-qn), gray rows 1.5e-8..2.7e-7 | 20 / 3 | 10 / 1 recovered by re-solve A | A: on 10 faces its mu-free factor's perturbed pivots return a point far off the box (bound 3.8e-5..1.0) or not stationary (3.3); on 3 the exact face still leaves the row at 2.3e-8..8.7e-8. B: refinement against the unregularized system is refused at its first step (no strict decrease), so the candidate keeps the incumbent's rows (1.5e-8..2.7e-7). |
| HS88 main (sqp-qn) gray | 3 / 0 | 3 recovered (A) | B leaves the row (as above). |
| STEENBRG m59, HS84 m7 | 1 / 2 | recovered (A and B for HS84) | -- |
| CRESC50 soc m184/207/241, stationarity 1.3e-5..8.5e-4 | 3 / 3 | refused | both variants' candidates still read S 7e-5..8.7e-4 with rows exact: the face's own solve is not stationary to 1e-8 on this face (reduced curvature ~1e5 over a 5-row face in R^6 under a TR window); S names no member, so no return. |
| YORKNET rest-main stationarity 1.5e-8 / 1.5e-7 | 1 / 1 | refused | A: candidate off the box (1.0); B: S 1.1e-8 / 7e-8, just past tau_S. |
| SPANHYD (default) gray | 2 / 9 | 0 / 6 recovered by gray returns | base m12/m77: A's candidate off a bound by 1.1e-8..1.2e-8 relative; B's breaks a row (8.5e-5) or keeps it (8.2e-8). On arm m41/m60: 16 gray returns spent, rows still 1.9e-8 / 3.9e-7, re-solves spent at earlier exits. |
| LEWISPOL elastic (on arm, default and sqp-qn) gray | 0 / 4 | refused under A | A: the mu-free solve breaks an elastic row (2.1e-4); **B recovers all four**. |
| NET3 elastic m8 (base), QCAPRI (MM) gray | 2 / 1 | refused | NET3: 16 gray returns, re-solves spent; QCAPRI: equality rows priced at 1.5e6..5.8e6 (footprint 1.6e-3 absolute, 2.6e-7 relative) on a degenerate face; 6 returns, re-solves spent. |
| on arm, trajectory changed (MSS1 soc m75/m81, SPANHYD m77, QCAPRI) | 0 / 4 | kNumericalError / kIterationLimit with no failed reading at the end | an earlier exit's return or refusal moved the walk (and the on-arm fallback) to a different ending. |

**c. Correct nonconvex optima on an untrusted verdict: 19 of 24 (base) and 20 of 29 (on) survive the
one re-read** (all MESH, ACOPR118, ACOPP57, HS108 and most HS88/HS92 restoration QPs read a trusted kOk on
a fresh factorization; BRITGAS m15, DNIEPER elastic m1/m2, HS27 m2, YORKNET m8 and, on the on arm, HS92
m28/m31/m33/m36/m37 do not).

**d. Net correct optima** (before -> after; A default / A sqp-qn / MM): base 2090 / 2531 / 68 -> 2079 /
2524 / 67; on 2221 / 2601 / 74 -> 2204 / 2597 / 73. (The brief's MM on-arm base rate of 77 is not what the
m8 binary replays here: the stage-A m8 pass, identical to base2, reads 74.) Every loss is in the (b) or
(c) set; the gains are the HS84 bands (4 base, 2 on). So net = -(unrecovered b + c) + gains exactly, on
every corpus and arm.

**e. Cost on QPs correct in both.** Minors and factorizations identical on every corpus on the base arm
and on A sqp-qn and MM on the on arm; A default on arm: minors 93,386 -> 93,659, factorizations 115,407 ->
116,144 (the SPANHYD QPs recovered through gray returns). Outside `factorizations`, on those QPs: A
default base 19 inertia re-reads; A default on 20 re-reads, 8 re-solves and 11 more polish solves (182 ->
193); A sqp-qn 10 (base) and 3 (on) re-solves; MM none. The release path (sign / complementarity) never
fired on the corpora (`terminal_cert_releases` = 0 everywhere): every complementarity failure was
repaired by the re-solve, and no sign failure was read.

**f-i. Not done** (the round stopped at b): no NLP TRAIN sweep of the candidate (the m8 4f1cf3269 base
sweep was built and run in the lane, 547 / 547 cells clean, `b/nlp/sweep/base`), no full ctest (the QP
suites were run, 9.4), no PR, no CI.

**Ruling 6 (the cap on elastic rungs).** No dump in the three corpora carries a finite cap (they were
written on the default path), so no rung read one: 0 cap failures on the on arm by construction. The
four NLP labels do not set `converged_refinement`, so the sweep would read none either; a count needs an
exact-step NLP run, not done.

### 9.4 Tests

`tests/qp/test_qp_terminal_enforce.cpp` (13): the re-solve recovering a gray row and a zero-motion
stationarity failure; each reason refusing once the repairs are spent (row_structural, row_gray, bound,
cap, sign, stationarity, complementarity, second_order); the release budget and the gray return; the one
inertia re-read (a saddle refused, a pinned local minimizer certified, the second untrusted exit
refused); rulings 4 and 5 (the re-priced z exported; the negligible threshold; the export helper's
invariant); every walk kOptimal holding; `refine_on_face` refusing a wrong-signed face. The stage-A tests
pass unchanged. Release, `ctest -R qp` over the ordinary and seam QP executables: 258 of 258 built tests
pass (`b/ctest-qp-Release.log`; the filter also matches four SQP/example targets not built in that tree,
reported "Not Run"). No existing QP test pinned a kOptimal the certificate now refuses. The SQP, solver
and Debug suites were not run (the round stopped).

### 9.5 For the ruling

The data says the face re-solve is the binding limit, not the tolerances: on most refused faces the
working set's rows are dependent or nearly so (multipliers of 1e6 on MSS1/QCAPRI), the regularized
compromise is the only answer the face has, and neither re-solve variant reaches the unregularized
system's answer at 1e-8. Options, none taken here: (i) both variants within the two-re-solve budget (13 of
24 on the on arm, 10 of 28 base, inferred); (ii) a rank-revealing re-solve of the face (drop the
dependent rows, as the walk's ws_independence machinery can); (iii) the note's pre-registered fallback
`tau_P = 100 feasibility_tol` (section 4.2), which ruling 1 forbids and is listed only because the note
named it; (iv) accept kNumericalError on these as the honest answer and judge the NLP cost.

### 9.6 Stage B evidence, round 2 (merged with m8 `605befac8`; NLP cost measured)

Ruling for this round: the QP recovery target is waived; unrecovered refusals stand as honest
`kNumericalError` PROVIDED the NLP-level cost is acceptable. Nothing in the algorithm was changed. The
branch was merged with m8 `605befac8` (the Farkas change; conflicts in `CHANGELOG.md` only, both entries
kept; source count 70) as `8f48e2f75`. Evidence: `$HVB_DATA/tmp/qp-terminal-cert/b/round2/` (README
there).

**Verdict: the cost is NOT acceptable as it stands.** Five NLP cells solved on the base are lost,
every one reproduced solo; no cell is gained from the certificate (the two cells that improved on the
candidate, below, are trajectory side effects, not recoveries of refused QPs).

**ctest, merged tree, full suite.** Release 26 of 4648 fail; Debug 24 of 4648 fail (4650 registered, the
rest skipped or disabled as on every build). The tests were not edited or re-pinned. Reason codes were
read from a scratch copy that prints the refusal reason (stderr only, not committed) and each failing
test re-run alone.

| failing test(s) | what it pinned | cause |
|---|---|---|
| QpE2WorkingSet.ADeclinedRide...SteenbrbRestorationQp4/5/6 (Qp4 Release only) | kOptimal on a STEENBRB restoration QP | refused, `second_order_unverified` (1 each) |
| QpPlatformRetake.TheCoupledScaledFixtureIsSolvedAtEveryScale; ...YorknetRestorationQp26EscalatesToTheMatchedRetake; QpYrkRefusedExchange.YorknetRestorationQp26Border / Refactorize | kOptimal (fixtures at 6 scales; YORKNET qp 26) | refused, `second_order_unverified` (6; 1; 1; 1) |
| QpWa1AscentFootprint.SyntheticRide...; QpWalkDegen.TheStrictRowCertificateRefusesLewispolsFalseOptimum | kOptimal (synthetic ride; LEWISPOL qp) | refused, `row_gray` (2; 1) |
| Threads.ZeroLeavesEveryFactorAtTheBackendDefault | a hot handle on the SQP exit | `row_gray` walk refusal + `sign` refusal in `refine_on_face`; no kOptimal exit |
| SqpSolverRestorationSeed x6 (TheSeedOffer...Dense, TheExhaustedLadder...Dense, AJacobianPoisoned...Dense, TheSeedsEvaluationIsCountedExactlyOnce x3) | seed offers / evaluation counts on a restoration run | `row_gray` walk refusals (1,1,33,1,1,2) |
| F7ColdScaleSmoke.TheR6SignSweep... x2; CorpusTask6bPhaseB.TheShippedKSsnConfigurationIsUnmovedByTheFourLevers | the sign sweep repairs exported face prices; the shipped kSsn counts | `sign` refusals in `refine_on_face` (6; 4; 2): the sweep's repair target now refuses |
| QpCertificateSign.WrongSignInsideTheRelativeToleranceIsCertified | exported z = (5, -5) for a wrong sign inside tolerance | no refusal: the certified exit exports the re-priced multipliers (ruling 4), -2.5e-9 / 5e-9 (inferred from the values) |
| QpDegeneracyArm.CertificateToleratesABoundViolation... | x returned bit-for-bit as presented | no refusal: x returned is 0, the presented -2.5e-7 off the bound is gone (inferred: a re-solve adoption or the bound export) |
| QpWitnessSeam.C2Guard_..., FX3_... | x = (0.5, 0.5) pinned | no refusal: x now (0.50000001, 0.49999999) (inferred: a re-solve adoption) |
| HsSweepCorpus.Corpus, Hs15WarmKdOffWithTheFailedSubproblemStep (Release only; the pins are NDEBUG-gated) | HS10/HS15 major and full-step counts (28/42 -> 26/40; 29 -> 28) | no refusal: trajectory moved by repairs/exports |
| B1Gate.TheWatchdogRestoreCarriesTheComplementarityGate... | a refused warm triple must not end kOptimal (expects kIterationLimit) | no refusal: ends kOptimal with complementarity 1e-12 (the certificate passes it) |
| SqpSolverAdaptiveMu.MuScheduleIsQuantizedAndMonotoneDenseArm (Debug only) | a decade drop in Debug | trajectory moved; not diagnosed |

So of the 26 (Release): 19 pin a kOptimal (or a run of them) the certificate now refuses -- second_order_unverified
7 tests, row_gray 8 plus the Threads test, sign-refusing sweep repairs 3; 4 pin a value the certified
exit exports differently (CertificateSign, DegeneracyArm, C2Guard, FX3); HsSweepCorpus x2 pin
trajectory counts and B1Gate pins a non-kOptimal ending. Debug adds the AdaptiveMu trajectory test and
lacks QpE2 Qp4 and HsSweepCorpus x2. No human-trace golden moved. Skipped tests (thread-scope, a few
YORKNET-gated) are environment skips as on any build.

**NLP TRAIN sweep, 547 cells (four labels), candidate vs the base sweep of m8 `4f1cf3269`.** The base
differs from m8 `605befac8` only by the Farkas change, which measured 547/547 identical at status /
iteration / factorization level, so the existing base sweep is the comparison. Co-run protocol as the
base sweep (4 processes pinned one per physical core, `MKL_NUM_THREADS=1`, 600 s deadline per cell;
counters and statuses only, no wall-clock claim). The candidate binary is the merged tree plus a
stderr-only observation patch (the process-wide sum of the `terminal_cert_*` counters, which no
SqpCounters field carries); every loss was re-run solo with the unpatched build too and matched the
patched one bit for bit. Pre-flight: 547 rows; 545 complete; two cells hit the 600 s deadline
(sqp-qn YORKNET, sqp-ipm MSS2, below); no exception rows; no SSN start-price throws appeared in either
sweep. Base 547/547 clean.

| label | optimal base -> cand | acceptable | numerical_error base -> cand | iterations, cells solved in both | factorizations, same |
|---|---|---|---|---|---|
| default (136) | 125 -> 124 | 0 -> 0 | 6 -> 7 | 2548 -> 2555 | 324743 -> 345815 |
| sqp-qn (137) | 113 -> 112 | 2 -> 2 | 10 -> 10 (+1 deadline) | 2796 -> 2750 | 27902 -> 21740 |
| sqp-ssn (136) | 121 -> 121 | 0 -> 1 | 7 -> 8 | 2502 -> 2510 | 301070 -> 328174 |
| sqp-ipm (138) | 123 -> 121 | 0 -> 0 | 8 -> 10 (+1 deadline) | 2468 -> 2447 | 418146 -> 402089 |
| all (547) | 482 -> 478 | 2 -> 3 | 31 -> 33 (+2 deadline) | | |

Every status change (base -> candidate):

| label | cell | change | iterations | factorizations |
|---|---|---|---|---|
| default | NET3 | optimal -> numerical_error | 13 -> 51 | 30607 -> 45600 |
| sqp-ssn | NET3 | optimal -> numerical_error | 13 -> 51 | 30844 -> 46442 |
| sqp-ipm | NET3 | optimal -> numerical_error | 13 -> 51 | 30607 -> 45600 |
| sqp-qn | SAWPATH | optimal -> numerical_error | 36 -> 21 | 47399 -> 57792 |
| sqp-ipm | HS91 | optimal -> numerical_error | 62 -> 62 | 1653 -> 2506 |
| sqp-qn | YORKNET | numerical_error -> deadline (600 s) | | |
| sqp-ipm | MSS2 | numerical_error -> deadline (600 s) | | |
| default | YORKNET | numerical_error -> numerical_error | 12 -> 229 | 32503 -> 42594 |
| sqp-ssn | YORKNET | numerical_error -> max_iter | 12 -> 229 | 32734 -> 36558 |
| sqp-ssn | ALLINITC | max_iter -> acceptable | 300 -> 191 | 3036 -> 895 |
| sqp-ssn | WATER | max_iter -> optimal | 286 -> 45 | 2286 -> 1081 |

(The default-label YORKNET row is the same status; listed because it ran 229 iterations.) 537 of 547
cells keep their status; 489 of those are identical in iterations, factorizations, objective and the
four KKT residuals; the rest differ in counters or last digits (full list in `round2/cmp-out.md`).
Two cells improve (ssn WATER, ALLINITC), neither a refused-QP recovery.

**The `terminal_cert_*` counters, summed per label** (cells that ran to completion; the two deadline
cells carry none):

| counter | default | sqp-qn | sqp-ssn | sqp-ipm | total |
|---|---|---|---|---|---|
| reads | 7799 | 12177 | 6015 | 6447 | 32438 |
| readings failing: row_gray / stationarity / complementarity / second_order | 278 / 0 / 1 / 14 | 32 / 1 / 0 / 0 | 71 / 0 / 2 / 9 | 60 / 0 / 1 / 9 | 441 / 1 / 4 / 32 |
| row_structural, bound, cap, sign failing readings | 0 | 0 | 0 | 0 | 0 |
| weakly_active readings / reprices | 2455 / 296 | 1998 / 222 | 2317 / 217 | 2355 / 179 | 9125 / 914 |
| resolves / adoptions | 195 / 3 | 59 / 26 | 23 / 2 | 25 / 3 | 302 / 34 |
| gray returns / releases | 126 / 1 | 11 / 0 | 62 / 2 | 53 / 1 | 252 / 4 |
| inertia re-reads / flips | 18 / 4 | 0 / 0 | 9 / 0 | 11 / 2 | 38 / 6 |
| refusals | 166 | 22 | 18 | 16 | 222 |
| bound exports | 0 | 0 | 0 | 0 | 0 |

(These sums are the QpCounters the driver folds in at its walk-solve sites. The tests above show
`refine_on_face` refusals (sign, row_gray) and the HS91 solo run shows 39 of them against 4 in this
table, so the `refine_on_face` readings are NOT in these sums -- inferred from those counts, the fold
site was not traced. Refusals fall in 24 cells; default YORKNET alone is 151 of the default 166.)

**What the SQP did with them.** `qp_numerical_exits` summed over all cells: default 366 -> 546,
sqp-qn 105 -> 109, sqp-ssn 116 -> 143, sqp-ipm 586 -> 587; `qp_failures_routed` 26 -> 30, 37 -> 36,
32 -> 34, 68 -> 41; retry rungs (shrink / cold / algebra / regularization) default 31/11/5/3 ->
34/12/5/3, qn 22/10/9/4 -> 19/8/8/3, ssn 34/13/5/3 -> 36/13/6/3, ipm 56/27/15/4 -> 45/17/6/3. The
ladder exists and fires, but on the lost cells it ends in `numerical_error`.

**The five lost cells, solo (box-lane --exclusive, base and candidate, each alone):** all five
reproduce, bit-identical to the co-run values (status, iterations, factorizations, objective). Refused
QP, as `(refusal reason) -> driver iteration of the failing QP`, from the patched build's stderr (the
driver iteration counter, restoration sub-driver included, so numbers repeat across phases):

- NET3 (default / ssn / ipm, identical): second_order_unverified -> 11; row_gray -> 22; row_gray -> 3
  (and four more kNumericalError exits with no certificate refusal: iterations 41, 15, 17, 45). Base had
  one exit.
- SAWPATH (sqp-qn): row_gray -> 4, 5, 6 and stationarity -> 44; four exits (0, 2, 36, 48) without a
  certificate refusal. Base had eight exits and still solved.
- HS91 (sqp-ipm): 39 row_gray refusals in `refine_on_face` and then row_gray walk refusals at
  iterations 58, 59, 60 and 61 (four in a row), ending numerical_error at objective 1.36190 against
  the base's 1.36266 at optimal.

The deadline cells, solo: sqp-qn YORKNET base numerical_error at 113 s, candidate not done at 600 s
(refusals: stationarity x2, row_gray x1 among eight exits); sqp-ipm MSS2 base numerical_error at 516 s,
candidate not done at 600 s (first QP refused, second_order_unverified, at iteration 0). Neither was
solved on the base; wall-clock is informational.

**The MM on-arm 74 vs 77 discrepancy (resolved, report only).** The Stage-A m8 pass ran with a 300 s
per-QP cap (`pass-m8-B.log`: rc=124 at 300 s); the published 77 ran under the 600 s cap
(`walk-degen-land-B-g1`). Three on-arm MM QPs hit the 300 s cap in the Stage-A runs, in both the m8 and
the candidate passes, and are correct optima at 600 s: POWELL20 (landed 280 s), QSHELL (337 s) and
STADAT3 (167 s, slowed under that pass's co-run load). The base arm of the same QPs solves in 135 / 171 /
160 s in the Stage-A pass. So 77 - 3 = 74; no certificate effect, a wall-cap and load artifact.

**Not done:** the unpatched-binary sweep of all 547 cells (the sweep ran the observation-patched
binary; the five lost cells and the two deadline cells were reproduced with the unpatched one);
gains by refusal reason per major index for every cell (only the reproduced losses were decoded); a
Mac build.

**Outcome: no PR opened.** Criterion for a PR was no reproduced solved-cell loss; there are five.

## 10. A stationarity reading whose rounding excuse is bounded at tolerance level (v0.2.1)

### 10.1 The hole

The S reading subtracts each column's rounding floor `fl_i = c_i u (m_i + |z_i|)`, the error bound
of evaluating `r_i = (Hx + g + Ae' le + Ai' li - z)_i` in double, and `m_i` grows with the
multipliers. Commit f31f55844 capped the floor at the data scale `s = max(1, ||g||inf, ||Hx||inf)`,
which still certified a residual as large as the data itself: a constructed QP with multipliers
of `+-2^56` on two identical rows and a residual of `0.5 s` held at d98e80276
(`QpTerminalCertificate.HugeMultipliersHideHalfTheDataScale`). The cap could not be `tau_S s`,
because SAWPATH qp1, a correct optimum, needed a floor of about 1.5 against `s = 356`.

### 10.2 What SAWPATH qp1 actually needs (measured, offline, exact rational arithmetic)

The large terms on SAWPATH qp1 come from the MATRIX, not the multipliers: entries of `Ae` up to
6e10, column 4 has 576 nonzeros and a largest term of 7.3e12, while the returned multipliers are
moderate (`|le| <= 216`; the minimum-norm least-squares multipliers are no smaller, max 154). The
exact residual of the returned doubles at column 4 is 4.9e-4, 137x `tau_S s` at the fixture's
`optimality_tol` of 1e-9. So no reading of THOSE doubles certifies the answer at tolerance level,
and a double-double (Dot2) evaluation would not change that: it judges the same doubles more
accurately. What does certify it is better doubles: the necessary multipliers are representable to
within the tolerance, but the walk's own solve (accurate to the system's conditioning times u) did
not deliver them. Iterative refinement against the exact residual on a fixed Tikhonov factor
(below) takes the exact residual from 137x the tolerance to 1e-2 of it in an offline replay and to
`3.8e-14 s` in the implementation.

### 10.3 The rule

A column holds iff `R_i <= tau_S s + min(fl_i, tau_S s)`, where

- `R_i = |r_i|` computed in double where `fl_i <= tau_S s`: the computed value is within `fl_i` of
  the exact residual of the returned doubles, so the true residual is at most `3 tau_S s`;
- `R_i` is the EXACT residual of the returned `x`, `le`, `li` and the re-priced `z`, where
  `fl_i > tau_S s` (an integer long accumulator over every product, `ExactAccumulator`, rounded once
  and inflated by `(1 + 3u)`): the true residual is then at most `2 tau_S s`, whatever the
  multipliers' size. An active column is re-priced on the exact value (step 0's rule, read exactly).

**What is certified about the returned multipliers.** The certificate reads the walk's effective
problem, where a trust-region-held variable is a pinned column priced by its bound multiplier. The
walk then exports without that price (`QpSolution::tr_active`: `z(i) = 0` and `bound_state` kFree,
by design). So for the RETURNED `x`, `lambda_e`, `lambda_i`, `z`: stationarity is certified on every
column not held by a trust-region bound; on a trust-region-held column the returned residual is that
bound's multiplier, and its SIGN is certified (D), not its smallness. (One-dimensional example,
`H = 0`, `g = -1`, radius 1: the answer is `x = 1`, `z` returned 0, the residual is -1, the
multiplier of the upper trust-region bound; test
`QpTerminalCertificate.ATrustRegionHeldColumnReturnsItsBoundMultiplierAsTheResidual`.)

**Rounding floor with underflow.** The floor `fl_i` also carries `(c_i + 4)` times `denorm_min`, the
absolute error of the standard model with underflow (Higham, Accuracy and Stability of Numerical
Algorithms, Sec. 2.1): a column whose products all underflow to zero otherwise reads `fl_i = 0` and
a residual of hundreds of `denorm_min` is trusted as zero. The term is about 1e-321 and moves no
realistic floor; a column it pushes over `tau_S s` is read exactly. Test
`QpTerminalCertificate.UnderflowingProductsDoNotHideAResidual`.

So the excuse for rounding is at most `tau_S s` on every column, and every certified column's true
residual for the RETURNED multipliers is within `3 tau_S s`; the other readings are unchanged. Both
exits are the same test against the same multipliers, so soundness does not depend on which branch a
column takes.

**Repair (completeness, not soundness).** When S fails on a column whose floor exceeds `tau_S s`
(`floor_ratio > 1`), the certificate is read once more on multipliers fitted afresh at the same point
and working set (`detail::certificate_multiplier_fit`) and they are exported iff the whole
certificate then holds (`enforce_terminal_certificate` step 1b, on the incumbent and then on the face
re-solve's candidate; `refine_on_face` likewise):

- unknowns: every equality row and every working inequality row, scaled to unit norm over the
  fit's columns `F` (free and strictly inside the box; active columns keep a free `z` priced from the
  answer), so the fit minimizes the TERMS and is scale invariant: ALLINITC's necessary 2.2e9 on a row
  of norm 1.3e-8 keeps its size, MSS1's 1e70 on rows of norm 1e-35 is never produced;
- the fit `min ||(Hx + g)_F + M y||^2 + rho ||y||^2` (rho = 1e-10) through the quasi-definite system
  `[I, M; M', -rho I]` in a local `KktFactor` (hven::linear; no Eigen sparse factorization);
- refinement on the same factor against the exact residual of the current multipliers, at most 10
  steps, best vector kept, stopping at 0.1 `tau_S s`; first from zero (the small multipliers), then,
  if that does not reach the target, from the multipliers held (Tikhonov keeps a necessary component
  on a direction of singular value below `sqrt(rho)` near zero; a correction from multipliers that
  carry it keeps it). SAWPATH qp1 is certified by the warm-started refinement;
- signs: the worst wrong-signed working row leaves the fit (lambda = 0), or the worst wrong-signed
  active column enters `F` (z = 0), and the fit is taken again, at most twice.

Budget: two fits per solve, each one factorization plus at most two more for sign drops, counted in
`diagnostics.terminal_certificate.resolves` (an adoption in `resolve_adoptions`). The QP's public
counter layout is unchanged (patch release).

**Degenerate active sets.** The sign loop is a heuristic, not NNLS (Lawson-Hanson): on a degenerate
face it can drop the wrong member and miss a right-signed vector. That costs completeness only. The
fit's answer is never trusted: the caller re-reads the whole certificate, signs (D), complementarity
(C) and second order included, on what comes back, so a wrong-signed or non-stationary fit is
refused as any other answer would be. A point that is not stationary for ANY multipliers (MSS1 m16-30)
stays refused, whatever the fit returns.

### 10.4 Prior art (documentation and papers; no solver source was read for this section)

- Ipopt scales its dual infeasibility by `s_d = max(s_max, (||lambda||_1 + ||z||_1)/(m + n)) / s_max`
  (Waechter and Biegler 2006, eq. (5)): the excuse grows with the multipliers, the behaviour this
  section removes from the QP kernel's certificate.
- Exact-rational iterative refinement is the established way to certify an LP/QP answer whose
  floating-point residual cannot be trusted: SoPlex's iterative refinement for LP (Gleixner, Steffy
  and Wolter, "Iterative refinement for linear programming", INFORMS J. Computing 2016) refines a
  double primal-dual pair against residuals computed in rational arithmetic; QSopt_ex verifies in
  exact arithmetic. The fit here is the same idea restricted to the multipliers at a fixed point and
  working set.
- Mixed-precision iterative refinement for least squares: Higham, *Accuracy and Stability of
  Numerical Algorithms*, 2nd ed., ch. 12 and ch. 20; Demmel, Hida, Li and Riedy, "Extra-precise
  iterative refinement for overdetermined least squares problems" (ACM TOMS 2009).
- Accurate dot products: Ogita, Rump and Oishi, "Accurate sum and dot product" (SISC 2005) -- Dot2
  is NOT sufficient here (its error bound still carries `u^2 m_i`, which MSS1's 1e70 terms make huge);
  the long accumulator (Kulisch) is exact.

### 10.5 Measured (counters only)

**Audit dumps** (every kOptimal main-QP answer of the 119 TRAIN cells, keys off: 2172 exact, 3104
quasi-Newton), replayed through `hven_qp_oracle_replay` (base arm) at d98e80276 and at the change:

| | exact | quasi-Newton |
|---|---|---|
| answers with a floor above `tau_S s` on some column (kOptimal at d98e80276) | 5 (ALLINITC m23-27; active column) | 5 (CRESC100 m59-61, CRESC50 m169-170; free columns) |
| of those, a free-column residual above `tau_S s` (i.e. the floor was NEEDED) | 0 | 0 |
| of those, certified by the exact reading (no fit) | 5 | 5 |
| largest exact residual / `tau_S s` among them | 0.556 (ALLINITC) | 0.008 |
| answers refused by the new rule | 0 | 0 |
| fits tried / adopted | 0 / 0 | 15 / 0 (MSS1 m16-30, already kInexact since f31f55844; not stationary for any multipliers) |
| factorizations added | 0 | 18 (one per fit, two on m22, m28 and m30) |
| replay outcome vs d98e80276 (status, x, le, li, z) | identical, 2172 of 2172 | identical, 3104 of 3104 |

About 10% of the dumps do not replay faithfully (the replay status differs from the recorded one:
CRESC50, HS88, HS92, MSS1 and others); the identity above is replay-to-replay.

SAWPATH qp1 (fixture `e2-d4/C11_SAWPATH_qp1.txt`): kOptimal at d98e80276 under the data-scale cap;
kInexact (stationarity, 137x) under the new rule without the fit; kOptimal with the fit
(`multipliers_repaired`, stationarity `3.8e-14 s`, two factorizations: the face re-solve and one fit).

**TRAIN cells** (119 problems x {default, sqp-qn}, keys off, hven-sqp lane, counters only), the
change (pin 162fc2468) against the previous rule (r5 "repaired" arm, pin 786cb86e8; the commits
between add only an experimental key, off, and a changelog entry):

| mode | cells | solved before / after | cells whose counters move | statuses, objectives, majors, factorizations |
|---|---|---|---|---|
| exact | 119 | 110 / 110 | 0 | identical |
| quasi-Newton | 119 | 107 / 107 | 1 (MSS1) | identical (MSS1 stays `acceptable` at -15.00000014, 86 majors) |

MSS1 (quasi-Newton): four subproblem answers (two main, two second-order correction) that the
data-scale cap had certified now fail stationarity and leave kInexact, which the driver accepts
(`qp_inexact_accepted_main` 37 -> 39, `_soc` 12 -> 14; `resolve_adoptions` 14 -> 10). QP minor
iterations 1481 -> 1483. Certificate factorizations (`terminal_certificate.resolves`, not in
`factorizations`): 112 -> 158 on MSS1, the only cell that moves, so over the 238 cells the total is
142 -> 188 (+46), the geometric mean of the per-cell ratio (max(count, 1)) is 1.0014, and the total
without MSS1 is unchanged (30 -> 30). `harness_factorizations_total` 925 -> 927 on MSS1.
