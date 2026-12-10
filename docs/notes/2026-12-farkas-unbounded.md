# Farkas certificates and unbounded columns (2026-12)

Branch `farkas-unbounded` from m8 5aded0a55. Data and scripts: `$HVB_DATA/tmp/farkas-unbounded/`
(`harness.sh`, `transitions.py`, `count.sh`, the TRAIN sweeps `sweep-base/`, `sweep-fix/`), harness
runs `$HVB_DATA/qp-corpus/runs/farkas-unbounded-{base,base2,fix,fix2}-{Ad,Aq,B}`. Counters and
statuses only; every sweep and replay is a co-run per CLAUDE.md section 7 (one process per physical
core of one box lane, `MKL_NUM_THREADS=1`); no wall-clock is quoted.

## 1. The defect

The walk certifies `kInfeasible` only on a verified Farkas certificate. With rows `Ae x = be`,
`Ai x <= bi`, multipliers `y_e` (any sign) and `y_i >= 0`, put `w = Ae'y_e + Ai'y_i`. Every feasible
`x` has `w'x <= y'b`, so the QP is infeasible when `min over the box of w'x > y'b`. That minimum must
be FINITE: `w_j > 0` needs a finite lower bound on `x_j`, `w_j < 0` a finite upper bound.

`QpEngine::farkas_certifies` (the one predicate behind the add-site certificate, the dead-end
certificate and the terminal classification) widens `w_j` by its rounding bound
`e_j = gamma * (|A|'|y|)_j` and takes the corner minimum of the interval times the box. Before this
change it also SKIPPED a coordinate whenever the needed side was unbounded and `|w_j| <= e_j`,
reading the interval as "zero". An interval containing zero does not prove the exact coefficient is
zero, and any nonzero exact `w_j` on an unbounded needed side makes the minimum `-inf` (a feasible QP
is rescued by a large `x_j`).

Fixture (`tests/qp/test_farkas_unbounded.cpp`), `x0, x1` free, `x2 in [0, 1]`:
`x0 + x1 + x2 <= 0` and `-(1 - 2^-53) x0 - x1 <= -128`. It is FEASIBLE
(`x = (-2^60, 2^60, 0)`, every product and sum exact in binary64). With `y = (1, 1)`: `w = (2^-53, 0, 1)`
exactly, `y'b = -128`. The old code read `|w_0| <= e_0` as zero, took `min w'x = 0 > -128`, and
certified infeasibility. Now the verifier refuses it, and the end-to-end solve is not `kInfeasible`
under either `converged_refinement` setting.

## 2. The rule

1. An unbounded needed side is never excused by a rounding bound.
2. EVERY column with an unbounded side (either bound at or beyond `infinite_bound`) has `w_j`
   evaluated EXACTLY (section 3). The selection is structural, never by the rounded `w_abs_j`. A
   column is "touched" when some product `a_ij y_i` has both factors nonzero; an untouched column
   is exactly zero. Exact `w_j == 0`: the column contributes nothing and carries no error term.
   Exact `w_j > 0` with `l_j` infinite, or `< 0` with `u_j` infinite: reject. Exact `w_j` nonzero
   on a finite needed side: the existing interval treatment, clipped to the exact sign's side
   (`[max(w - e, 0), w + e]` for positive), so nothing is weakened.
3. If exactness is refused (non-finite term, or a product below `2^-960`) on a column with an
   unbounded side, the certificate is REJECTED: no fall-through to the interval rule. The
   interval can be exactly `{0}` while the exact coefficient is not.
4. Columns bounded on both sides keep today's interval bound unchanged; they are never evaluated
   exactly.

Review finding (Codex review of this branch, confirmed): an earlier revision selected columns for
exact evaluation by `w_abs_j > 0` and let a refusal fall through to the interval rule. `w_abs` is a
rounded sum and underflows. One free variable, `Ae = [2^-600]`, `be = -2^420`, candidate
`y_e = 2^-500`: feasible at `x = -2^1020`, and the exact `w = 2^-1100 > 0` makes the box minimum
`-inf`, but `w` and `w_abs` both round to zero, so no column was selected and the verifier returned
true (a false `kInfeasible`). The refusal fall-through had the same hole (the interval is `{0}`
exactly there). Both are fixed by the rules above; the cases are tests in
`tests/qp/test_farkas_unbounded.cpp`.

## 3. The exact evaluation

`detail::ExactSum` (`include/hven/detail/qp/walk/exact_sum.h`, `src/qp/walk/exact_sum.cpp`). Each
product `a*y` enters as `p = fl(a y)` and `err = fma(a, y, -p)` (an exact split when no underflow
intervenes); every term enters a nonoverlapping expansion by Shewchuk's grow-expansion with Knuth's
TwoSum and zero elimination. The expansion is the exact real sum: it is zero iff no component
remains, and its sign is the sign of the last (largest) component. Exactness is REFUSED
(`ExactSign::kRefused`, sticky) when any input or partial sum is non-finite, or a nonzero product has
magnitude below `2^-960` (the TwoProduct error term is not representable near underflow; a product
that underflows to zero from nonzero factors is refused too).

The walk accumulates all flagged columns in one pass over the rows of `Ae` and `Ai` (both row-major),
so the cost is one product-add per stored entry of a used row that lies in a flagged column.

**Floating-point discipline.** The project default `HVEN_FP_MODE=SAFER_FAST` is `-ffast-math`
(`-fno-finite-math-only`), which reassociates TwoSum away. `exact_sum.cpp` is therefore the one
strict-FP TU in the library: `-fno-fast-math -ffp-contract=off` as source-file compile options on the
`hven` target (`/fp:strict` for MSVC-style frontends), plus `#pragma float_control(precise, on)`,
`fp contract(off)` and `fp reassociate(off)` in the file itself, which also hold in the
`HVEN_TESTING` object library (a different directory scope that the source property does not
reach). It is kept out of the PCH (source count 69): a PCH built under the target's fast-math flags
must not be consumed by it. Verified: the Release compile line for the TU carries
`-ffast-math -fno-finite-math-only ... -fno-fast-math -ffp-contract=off` (the later flags win); a
stand-alone check compiled with `-O3 -march=native -ffast-math` returns the correct sign for
`1e16 + 1 - 1e16` and for the `(1 + 2^-30)(1 - 2^-30) - 1` case WITH the pragmas and the wrong sign
(zero) without them. `tests/qp/test_exact_sum.cpp` is the standing proof (8 tests: the 1e16 case,
a product's rounding error deciding the sign, nonzero results at 2^-53/2^-106/2^-200 relative,
underflow-range refusal with the 2^-960 boundary admitted, non-finite and overflow refusal and its
persistence, order independence over 200x8 shuffles, and an `__int128` oracle on 20000 trials with
exact cancellations).

## 4. What the rule does to the existing tests

Under the strict rule alone seven tests moved `kInfeasible -> kNumericalError`. With the exact
evaluation:

| test | outcome |
|---|---|
| `QpE2WorkingSet.AnExactlyDependentBlockerOnFreeVariablesIsCertifiedInfeasibleAfterRefinement` | `kInfeasible`, original assertions (Release, Debug) |
| `SsnEngineLocal.InfeasibleQpIsSuspectedNotCertified`, `SsnEngineLocal.InfeasibilityIsReachedByBothRoutesAndOnBothShapes` | `kInfeasible`, original (both builds) |
| `QpEngine.RowHalfInfeasibleVerdictsCarryAVerifiedCertificate` | `kInfeasible`, original (both builds) |
| `QpEngine.ObjectiveInflatedMultiplierContradictionIsCertifiedOnTheIndependentWorkingSet`, `QpEngine.T6bObjectiveInflatedMultiplierBehavesTheSameInBothAlgebras` | the option-off a = 1e-3 cell: Release `kInfeasible`, Debug `kNumericalError` |
| `QpEngineStructuralViolation.T7A...` (now `T7ADeadEndExitRETURNSTheRefinedPointInBothAlgebras`) | Release `kNumericalError`, Debug `kInfeasible` |

The last two rows (and the Windows case below) are one family: `a (x0 + x1) = 1` against
`a (x0 + x1) <= 1 - gap`, both columns free, infeasible. The null-direction search ends at `y_e` close to `-y_i`; the verifier
accepts only if the exact `A'y` on the free columns is zero. `a` is not a power of two, so whether the
refinement lands on `y_e + y_i = 0` exactly is a last-bit matter. Measured on T7A in Release, the exact
`w_j` on both free columns is `-1.11e-18` (computed `w` agrees; `e_j = 1.26e-16`, which the old
code read as zero), with the lower side unbounded and the upper side too: no proof, and the
verdict is `kNumericalError`. The QP IS infeasible; the certificate the walk reached is not a proof of
it. These three tests no longer pin a verdict that depends on that landing: their pin is the
invariant (never `kOptimal`; `kInfeasible` exactly when a verified certificate is counted; the two
algebras agree). The refined point T7A is about is still asserted unchanged.

The same family showed up on Windows CI only (first PR run): `QpEngineBorder.BorderModeMatchesRefactorizeMode`
and `QpEngineBorder.RebuildUnderTinySchurCapMatchesRefactorize` compare the two working-set algebras
across a battery that includes the a = 3e-4 cell of the same family; there the border algebra ended
`kInfeasible` and the refactorize algebra `kNumericalError`. The comparison now accepts that pair as
agreeing on a QP with a column free on both sides, and requires equal statuses everywhere else.

Consequence worth knowing: on a QP with free columns, a certificate's `A'y` that is only zero to
rounding is not a Farkas proof, so a build-to-build FP difference can move a correct `kInfeasible` to
`kNumericalError`. A way to recover those verdicts rigorously is certificate repair (project the
computed `y` onto the exact null space of the free columns before verifying); it is not part of this
change.

**The three sites.** The add-site certificate (after `verify_farkas`), the dead-end certificate and the
terminal classification all call `farkas_certifies` (the last two through `verify_terminal_farkas`), so
they share the rule; there is no per-site copy. Of the tests above, the E2 test counts an add-site
certificate (`dep_infeasible_certificates`), and T7A and the a = 1e-3 cell count terminal-classification
certificates (`terminal_farkas_certificates`). No fixture was constructed for the dead-end site
(`dead_end_farkas_certificates`) or for a terminal-classification certificate on a FEASIBLE QP with an
exactly cancelling free column: the dead-end site needs the walk to stall on a structural violation, and
no small feasible QP found drives it there. The feasible fixture of `test_farkas_unbounded.cpp` is run
end to end under both `converged_refinement` settings and is never `kInfeasible`, and the verifier
itself (the one predicate all three sites use) is tested directly on its exact-cancellation and sign
cases.

## 5. Evidence

Each piece of evidence names the tree it was taken on. The production verifier changed after the first
measurements: commit `9bbeba78e` made the unbounded-side columns structurally selected (every column
with an unbounded side is evaluated exactly on every call, a refusal rejects the certificate). So:

* **Pre-fix tree** (library code at `261afa8e0`): the original harness comparison (base2 vs fix2), the
  cost counts, and the first TRAIN comparison below.
* **Fix tree** (`9bbeba78e`, then the m8 merge `0fb83b5e9` already in it): the fix-round harness
  (fix3 vs fix2), the fix-round TRAIN comparison, ctest Release and Debug, and CI.

* **Tests (fix tree).** Full ctest, Release and Debug: 4617 of 4617, zero failures. (The earlier 4610
  was on the pre-fix tree.) CI run 48478974037 is the check on the pushed fix tree.
* **QP oracle harness, pre-fix tree** (`harness.sh`, arms `base,on`, corpora Ad = A default 5930 cells, Aq = A sqp-qn
  7120 cells, B = Maros-Meszaros 226 cells). `base2` = replay binary built from 5aded0a55, `fix2` = this
  tree, same build configuration. Class and status transitions base2 -> fix2: **0 on all three corpora**
  (5930, 7120, 226 cells). Iteration, factorization, minor-iteration and reason columns: **0 cells
  differ** on all three. (The inherited `base` runs from the earlier scratch build agree with `base2`
  on Ad and Aq exactly; on B one wall-capped cell, Q25FV47 arm `base`, reads `cap` there and
  `numerical_error` in `base2` -- a base-vs-base difference of the 300 s cap, not of the fix.) No
  correct-infeasible verdict is lost and no false-infeasible appears.
* **Cost, pre-fix tree. These counts were taken BEFORE structural selection and now UNDERCOUNT:
  the fix tree evaluates every unbounded-side column exactly on every call, not only the flagged ones.**
  (A counting build of the pre-fix tree, replay-only over the same lists and arms; the patch
  is scratch and not committed): `farkas_certifies` calls and exact
  evaluations, summed over the per-process files of a base,on replay: Ad 1799 calls, 0 with an exact
  evaluation; Aq 2671 calls, 50 with one (62 flagged columns, 62 products; all 62 exact-nonzero, none
  refused); B 335 calls, 294 with one (293263 flagged columns, 851872 products; 44637 exact zeros,
  248626 exact nonzeros, 0 refused). B is the Maros-Meszaros set: its large QPs carry many free
  columns, and the 851872 product-adds are across 100 replay processes. 13 B processes hit the 300 s cap
  and wrote no count, and the counts are per process-exit. The exact evaluation adds one product-add
  per stored entry of a used row in a flagged column, once per certificate attempt, against a
  factorization per walk iteration; the factorization and iteration counters are bit-identical to
  base (above), so the added cost is not in the asserted currency. Wall-clock is informational and
  not quoted.
* **TRAIN, pre-fix tree** 141 problems, labels default / sqp-qn / sqp-ssn / sqp-ipm, 547 cells (17 deadline-truncated
  cells skipped, as in the ainf-fix sweeps), base = m8 5aded0a55, fix = this tree, same lane build
  recipe: **547 of 547 identical** (status, iterations, objective, feasibility, every counter; timing
  columns aside), no status changes. The base and fix sweeps both run to rc 0.

* **Fix round, harness (fix tree).** `fix3` = replay binary of `9bbeba78e`, compared with `fix2`, same
  arms and corpora: class and status transitions **0** on Ad (5930 cells), Aq (7120 cells) and B (226
  cells).
* **Fix round, TRAIN (fix tree).** 547 cells, fix3 = `9bbeba78e` (with the m8 merge `0fb83b5e9`) against the earlier
  sweeps (base = m8 5aded0a55; the pre-fix tree was identical to it): no status, iteration or factorization difference. 505 cells identical (timing aside) and 42
  differ only in symbolic-analysis side counters (`backend_symbolic_analyses`,
  `backend_symbolic_repeats`, `symbolic_analysis_reuses`), attributed to the m8 merge (the retained-analysis
  capacity change), not to the verifier. No cell lacks a status row.

## 6. The alternative not adopted: a radius-limited verdict

Instead of refusing, the verifier could certify "infeasible within `|x_j| <= R`" for a chosen `R` on
each unbounded coordinate, i.e. replace the infinite bound by `+-R` and use the corner minimum with
the rounding term `e_j R`. That is the standard way rigorous-bounds codes use a bounded box. As far as
read here: Neumaier and Shcherbina's safe bounding (Math. Programming 99, 2004, pp. 283-296) is
described by Hoen and Gleixner (Optimization Online, 2025) as correcting the computed dual by its
residual `eps = c - A'y` and paying for the correction in the bound with terms in the variable bounds
`l` and `u`, so "these bounds have to be finite and, ideally, as tight as possible"; the same paper says safe bounding "requires
bounded variables" and reports that problems with unbounded variables fall back to exact LP solves
much more often, and that presolve propagation is used to reduce infinite bounds. The Springer abstract
(as seen through its listing) states the guarantee for mixed-integer programs in which all variables can
be bounded rigorously by bounds of reasonable size. Jansson's survey "On verified numerical
computations in convex programming" (TU Hamburg preprint) gives the LP lower bound
`b'y + (d-)'x_up` with `d-` the negative part of the dual residual and `x_up` a rough upper bound on
the norm of an optimal solution (its primal boundedness qualification), and says that verified bounds
for LPs with free variables are in his SIAM J. Optim. 14 (2004) paper 914-935; it does not say, in
the text read, how the free-variable case is bounded, and the primary text of either 2004 paper was not
read. The consistent reading is the one adopted here: a residual on an unbounded coordinate multiplies
an unbounded quantity, so the bound is `-inf` unless the residual is exactly zero or the variable is
boxed by an a-priori radius. A radius verdict is sound only as a statement about the boxed QP, not
about the QP: it would say "infeasible with `|x| <= R`", a weaker claim the solver's `kInfeasible`
does not make, and `R` would have to come from the caller. Not adopted; refusing is the claim-preserving
choice, and the exact evaluation recovers the cases (exact cancellation) where no radius is needed.
