import QpKernelProofs.Farkas
import QpKernelProofs.Descent
import QpKernelProofs.RankCert
import QpKernelProofs.Inertia
import QpKernelProofs.TerminalOptimality
import QpKernelProofs.FgmCopositive
import QpKernelProofs.InertiaStationarity
import QpKernelProofs.VecNorm
import QpKernelProofs.RankRepair
import QpKernelProofs.Transitions
import QpKernelProofs.ModeB
import QpKernelProofs.FpModel
import QpKernelProofs.FpBulk
import QpKernelProofs.FpKernels
import QpKernelProofs.FpNecessity
import QpKernelProofs.FpSigma
import QpKernelProofs.FpRank
import QpKernelProofs.FpEta
import QpKernelProofs.Bridge
import QpKernelProofs.Label
import QpKernelProofs.LabelR6
import QpKernelProofs.TermNd
import QpKernelProofs.ExactAcc
import QpKernelProofs.FarkasExact
import QpKernelProofs.MarginBox
import QpKernelProofs.DerivedBox
import QpKernelProofs.DerivedSteps
import QpKernelProofs.Obligations
import QpKernelProofs.PoR5
import QpKernelProofs.PoScale
import QpKernelProofs.FrobTrackFp
import QpKernelProofs.FrobTrackFpFix
import QpKernelProofs.R1Fp
import QpKernelProofs.BandFp
import QpKernelProofs.WeylFp
import QpKernelProofs.CopFp
import QpKernelProofs.BLemmaFp
import QpKernelProofs.CongFp
import QpKernelProofs.DescentFp
import QpKernelProofs.LowRankFp
import QpKernelProofs.G16Models
import QpKernelProofs.PhaseOneArith
import QpKernelProofs.Phase1RT
import QpKernelProofs.TermRep
import QpKernelProofs.ResetModel
import QpKernelProofs.Phase1Labels
import QpKernelProofs.DriftModel
import QpKernelProofs.SnapBox
import QpKernelProofs.TwoSum
import QpKernelProofs.WindowInward
import QpKernelProofs.PhiConvert
import QpKernelProofs.LuCert
import QpKernelProofs.RepairInput
import QpKernelProofs.KernelTerminal
import QpKernelProofs.MultiplierBound
import QpKernelProofs.SlopeBound
import QpKernelProofs.EntryLabels
import QpKernelProofs.PricingRestart
import QpKernelProofs.PricingLink
import QpKernelProofs.PriceScale
import QpKernelProofs.RestoCertificate
import QpKernelProofs.RestoRadius
import QpKernelProofs.RestoReach
import QpKernelProofs.RestoCurvature
import QpKernelProofs.TermZero
import QpKernelProofs.TermQp
import QpKernelProofs.TermQpReach
import QpKernelProofs.TermQpTest
import QpKernelProofs.TermQpLeast
import QpKernelProofs.TermQpModels
import QpKernelProofs.TermQpEpochs
import QpKernelProofs.TermQpRepeat
import QpKernelProofs.TermQpPhaseOne
import QpKernelProofs.TermQpFront
import QpKernelProofs.RebasisStart
import QpKernelProofs.DualLimits
import QpKernelProofs.ReleaseLedger
import QpKernelProofs.DescentSearch

/-!
# QpKernelProofs: Lean formalization of the QP-kernel design (exact statements)

Formal statements of design rev8 §11 (the classical two-phase active-set QP kernel), in exact real
arithmetic. No floating-point layer. Every "models the design" statement cites the design section;
code file:line citations come when the kernel code exists. The per-theorem faithfulness
classification, what is not modelled, and the only sanctioned summary wording are in
`QpKernelProofs/README.md`.

* `QpKernelProofs.Farkas` — T6 (Theorem F, rev8 §5.4.3): box-Farkas soundness, the corrected
  equivalence F(ii), and the counterexample to F(ii) as written.
* `QpKernelProofs.Descent` — T2, exact part (rev8 §5.5): Lemma D and the step rule.
* `QpKernelProofs.RankCert` — T1, T3, T4, T5 exact parts (rev8 §5.2): Theorems S, R, G and Lemma B,
  and the counterexample to Lemma B's stated consequence for stored rows with `‖a‖ > 1`.
* `QpKernelProofs.Inertia` — T8 (rev8 §5.5, REP and INV-H; GMSW 1991 §2.4, Lemma 3.2): the
  subspace form of INV-H, its preservation by delete/add/re-impose/append, its equivalence with
  "the reduced Hessian has at most one non-positive eigenvalue", and the necessity of the guard.
* `QpKernelProofs.TerminalOptimality` — T-CC §1–§4 (terminal optimality of a nonconvex QP): the
  critical cone, T0 necessity, T0s (strict) as an equivalence, GMSW (2.2) / O1 / O2, O3, the
  one-at-a-time release counterexamples, Lemma KKT-DEC and the two driver claims.
* `QpKernelProofs.FgmCopositive` — FGM Theorem 3.6 (local minimality ⇔ copositivity of `Y₀ᵀHY₀`),
  existence of `Y`, and T0 sufficiency under FGM A2, A3, A5.
* `QpKernelProofs.InertiaStationarity` — the first-order half of GMSW's "delete only at a
  minimizer" (GMSW §2.4): descent after a wrong-signed deletion, the Z2 premise, and INV-H under the
  full guard.
* `QpKernelProofs.RankRepair` (with `VecNorm`) — T-LU r4: Theorem INV, FROB-TRACK (exact identity),
  WEYL-S, REP-DET, REP-LU and REPAIR-TERM-r4.
* `QpKernelProofs.Transitions`, `QpKernelProofs.ModeB` — T-R2 r4: Theorems APP, CONG and the
  mode-A swap (MS78 (22)), Lemmas ADD-K and RM, invariant I5, the exact core of PD-R (Rump 2006),
  Theorem MB, the TERM-ND counting core, and a counterexample to TERM-ND as stated.
* `QpKernelProofs.FpModel`, `FpBulk`, `FpKernels`, `FpNecessity` — the floating-point layer against
  the CODE (`origin/qp-kernel` @ `a4a67e874`, `fp_outward`): an abstract binary64 model, the
  outward-rounded primitives, `Γ(k)`, BK-DOT/BK-NRM/BK-ABS, necessity witnesses for the `N·η` terms,
  and a wrong-sign composition in R-FP's `c_hi`.
* `QpKernelProofs.FpSigma` — S-FP as implemented (`certify_sigma_min`): the returned `σ_lo` is a
  true lower bound on `σ_min(A)`; and `column_norms`.
* `QpKernelProofs.FpRank` — R-FP (`certify_rank`, with the intended post-fix `c_hi`) and G-FP
  (`grow_sigma`) as implemented are sound; Theorems R and G in coordinates.
* `QpKernelProofs.FpEta` — the five dropped-`η` mutants (`R-er-eta`, `R-G-eta`, `B-H-eta`,
  `S-eG-eta`, `S-eB-eta`): the gap lemma `Γ(k) − θ_k ≥ k(k+1)u²/4`, the `nrm2_hi` floor, and the
  soundness of each reading without its underflow term (`S-eB-eta`: for defined certificates).
* `QpKernelProofs.Bridge` — T-R2 r5 §7: BRIDGE-1, BRIDGE-2 and its monotonicity.
* `QpKernelProofs.Label` — T-R2 r5 §1.3 Theorem LABEL (status/report split), run independence, and
  the two decided disputes.
* `QpKernelProofs.LabelR6` — the 0.2.0 RELEASE labeller `QpSecondOrder` (r6 §1), its per-label claims
  and the negative results the release documentation cites.
* `QpKernelProofs.TermNd` — T-R2 r5 §§3–4 TERM-ND-r5: the machine without SWAP, the `ℕ⁵` measure,
  the window `B = 2n + 2|T₀| + 3`, concrete runs with re-basis, terminal states, and the finite set
  of stationary values of a quadratic.
* `QpKernelProofs.ExactAcc` — T6(b): binary64 decoding and the integer `ExactAccumulator` (exact
  products, `int64_t` safety, top-digit bound, exact `sign()`).
* `QpKernelProofs.FarkasExact` — T6(b): `farkas_exact_exceeds` decides the exact certificate, and
  composed with Theorem F(i) it certifies the QP's constraint system infeasible.
* `QpKernelProofs.MarginBox` — which threshold makes that certificate exclude every point of the box
  that passes a row test whose limit grows with the point.
* `QpKernelProofs.DerivedBox` — finite sides derived from the rows, for every point that passes the
  row test, and what the certificate over the derived box then excludes.
* `QpKernelProofs.DerivedSteps` — the steps from one row or one block to such a side, and the
  certificate for a threshold that covers the tolerance only.
* `QpKernelProofs.PoR5` — round-5 obligations REP-EXIST, PO-3 and PO-1(b) (APP's smaller
  eigenvalue: monotonicity, and the floating-point APP-FP bound).
* `QpKernelProofs.PoScale` — PO-SCALE: power-of-two scaling exact in the decode model (with the
  normal-or-zero guard), and (strict) local minimality and `H ≻ 0` on `null(A_W)` scale-invariant.
* `QpKernelProofs.FrobTrackFp` — FROB-TRACK-FP (T-LU r5 §3.3) transcribed and REFUTED: the
  down-rounded `a_lo ×dn a_lo` is `−η` when `a_lo²` underflows, `T₂ < 0`, and a valid run returns
  `Φ′_hi < 0`.
* `QpKernelProofs.Obligations` — round-5 proof obligations (PO-RANK-NEED, …).
* `QpKernelProofs.DescentFp` — T2, floating-point part (design §5.5, the approved 2026-12-14
  transcription; code `descent_certificate.cpp` @ `8eb564cb5`): AXPY and Claim AX (group 15a); the
  line-model bounds `ε_g`, `ε_h`, `γ_hi`, `κ_hi`, `κ_lo` (group 15b); CERT and Theorem D-FP, modular
  (on binary64 values, overflow included) and dense end-to-end (no overflow), with the `α ×dn α`
  endpoint proved sound (group 15c); the computed step-rule inputs admissible, with `α_s` as written
  REFUTED and guarded by a clamp at 0 (group 15d).
* `QpKernelProofs.LowRankFp` — the rows of `g + H x` and `H d` with `H = S + U Θ Uᵀ − V Vᵀ`: their
  bounds with inner products that are rounded themselves (code `low_rank.cpp`,
  `descent_certificate.cpp`), over matrices.
* `QpKernelProofs.G16Models` — group 16c (the G16 review fix round): consistency models for the
  group-16 headline theorems (PO-L2a guarded, CONG constructed) in `trivialModel`, and the
  logical-model witness that the UNGUARDED PO-L2a conversion can return a negative `σ_lo`.
* `QpKernelProofs.PhaseOneArith` — self-contained counting, headroom, 1-norm and
  round-to-nearest lemmas for the two-phase kernel's rules.
* `QpKernelProofs.Phase1RT` — one phase-1 iteration of the two-phase kernel. The ratio
  test and breakpoint search end at a passing stop, every exchange pivot passes the absolute element
  test, the per-call box keeps satisfied sides, and the size of a shift re-read.
* `QpKernelProofs.TermRep` — finite termination across basis repairs, with the bound on
  removals per label derived from the entry rule, for a fixed finite set of stationary values per
  epoch.
* `QpKernelProofs.ResetModel` — phase-1 re-entries are bounded by the reset schedule.
* `QpKernelProofs.Phase1Labels` — phase-1 label moves, the number of superbasics, and the
  work and separation of pricing passes.
* `QpKernelProofs.DriftModel` — one machine for the drift protocol, the drift checks and
  the exit answer, with bounds on protocol work, restarts, discards and re-evaluations.
* `QpKernelProofs.SnapBox` — a crossed pair within tolerance is snapped to one point,
  and the trust-region window cannot cross.
* `QpKernelProofs.TwoSum` — TwoSum is exact under any nearest rounding on the 53-bit
  grid with gradual underflow, and this does not follow from the abstract model.
* `QpKernelProofs.WindowInward` — the trust-region window with its sides rounded inward lies in
  the exact window, contains all its grid points and is never empty.
* `QpKernelProofs.PhiConvert` — a reading by approximate inverse rows bounds the squared Frobenius
  norm of the inverse without the dimension as a factor.
* `QpKernelProofs.LuCert` — slack reduction for `±1` slack columns, a lower bound on the
  smallest singular value from computed triangular factors, the all-slack basis, and the refresh
  rule for certified bounds.
* `QpKernelProofs.RepairInput` — with slacks selected first, a repair round removes
  structural columns only, and rounds are bounded by the structural columns at the start.
* `QpKernelProofs.KernelTerminal` — the guard for a skipped blocker, multipliers of a
  snapped variable, and infeasibility proved over a larger box.
* `QpKernelProofs.MultiplierBound` — a computable bound for the error of a computed multiplier, and
  when its sign is the sign of the exact one; a bound for the residual of a computed solution.
* `QpKernelProofs.SlopeBound` — a computable bound for the error of the computed slope of the sum of
  infeasibilities along a stored direction.
* `QpKernelProofs.EntryLabels` — inherited labels reconciled with a new box, completion
  of the basis, and a re-basis that keeps the basic slacks of equality rows.
* `QpKernelProofs.PricingRestart` — one pricing pass that starts again when the basis is
  factorized anew, with bounds on restarts and direction solves.
* `QpKernelProofs.PricingLink` — a run of the pricing pass in which a restart empties the ineligible
  set is mapped to a path of the label model, for the candidates that the rule prices; the direction
  solves and label rules over a sequence of passes.
* `QpKernelProofs.PriceScale` — prices divided by column norms: what a common factor of all rows, or
  the unit of one variable, does to the order of the candidates.
* `QpKernelProofs.RestoCertificate` — what the multipliers of an l1 feasibility restoration
  certify: a lower bound on the linearised constraint violation within a box and radii, its form for
  scaled rows and for convex rows, and the limits of the certificate.
* `QpKernelProofs.RestoRadius` — a candidate rule that gives such a bound with row multipliers
  alone and chooses the radii itself: what its acceptance means, and examples of its limits.
* `QpKernelProofs.RestoReach` — one distance within which a pass of that rule excludes a reduction of
  the linearised violation, and its computed form.
* `QpKernelProofs.RestoCurvature` — a lower bound on the l1 violation of nonlinear rows from the
  Hessian of the rows, for a possible later check; no procedure uses it yet.
* `QpKernelProofs.TermZero` — the active-set machine with departures of zero length: when its runs
  are finite, also across basis repairs.
* `QpKernelProofs.TermQp` — that machine on a quadratic program with sides fixed for the epoch and
  an exact ratio test: Facts A and B, and no infinite run if all active rows are independent.
* `QpKernelProofs.TermQpReach` — if the objective is bounded below a state of the method that is not
  terminal has a step; a terminal state is first-order optimal for the sides of the epoch.
* `QpKernelProofs.TermQpTest` — the tests from one solve with the basis are the predicates of the
  machine.
* `QpKernelProofs.TermQpLeast` — with fixed sides and an exact ratio test every run under a
  least-label rule is finite, with no condition on the active rows.
* `QpKernelProofs.TermQpModels` — countermodels, among them a run that cycles for ever with free
  choices, and small instances.
* `QpKernelProofs.TermQpEpochs` — the least-label result when the epoch changes finitely often in an
  arbitrary way; that the changes are finitely many is a hypothesis.
* `QpKernelProofs.TermQpRepeat` — the least-label rule, for the deleted label and the blocker, is
  needed only after the key of a departure has repeated at the same point.
* `QpKernelProofs.TermQpPhaseOne` — phase 1 with a fixed violated set is an epoch of the machine;
  one stay in phase 1 is finite under the repeat rule if the other changes of the epoch are finitely
  many; what a positive sum without a candidate says.
* `QpKernelProofs.TermQpFront` — the repeat rule with an order of the labels that may change, but
  not within a stall; labels that are moved to the front when a stall begins.
* `QpKernelProofs.RebasisStart` — a re-basis attempt at the start of a solve: what a rejected attempt
  restores, how far the estimate can fall over several attempts, when the trigger fires, and the
  factorizations of such a start.
* `QpKernelProofs.DualLimits` — what the dual test of the kernel says of a point that passes it, and
  when the labels that the loop leaves pass the test at the end.
* `QpKernelProofs.ReleaseLedger` — the ledger of releases: a phase releases finitely many labels.
* `QpKernelProofs.DescentSearch` — the search for a way down by the second order at a finished
  point: the step, what "none found" says of one label, and the end that is returned.

Build: `lake build QpKernelProofs`. Axiom audit: `lake env lean QpKernelAxioms.lean`, recorded in
`qp-kernel-axioms.txt`; every audited theorem depends only on `propext`, `Classical.choice`, `Quot.sound`.
-/
