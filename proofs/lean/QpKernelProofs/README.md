# QpKernelProofs: exact-arithmetic cores of the QP-kernel design

Lean 4 (mathlib) proofs about the QP-kernel design "rev8" (a classical two-phase active-set QP kernel
with certified working-set decisions), its later design rounds (T-CC, T-LU, T-R2, the r5 proof
obligations, the r6 release labeller) and the kernel code at pinned commits. Groups 1–8 prove
abstract exact-real cores of design statements, among them parts of §11 items T1–T6 and T8; they are
not a formalization of the full design (the groups 1–4 and 5–8 verdicts under Independent review
records below). Later groups add an abstract floating-point rounding model (`FPModel`) and an integer
model of the exact accumulator, and prove pieces of the shipped kernel code against them with
`file:line` citations at the pinned commits, exact cores of later design rounds, and conditional
schemas for code not yet written. Each statement cites the design section or the code lines it
models; what may be cited, and in which words, is the Permitted summary below. Group 18 (2026-12-21) is not
about the QP kernel but about the l1 feasibility restoration.

## Permitted summary

This is the only sanctioned wording for citing these results:

> Lean proves the previously reviewed abstract exact-real cores of Theorems S, R, G, Lemma B, F(i), corrected F(ii), Lemma D, the ideal step-rule safety properties, and the REP/INV-H invariant, including the previously reported counterexamples. For groups 5–8, Lean additionally proves: exact-real terminal optimality implications at an assumed KKT point; GMSW (2.2); simultaneous-release O2; convex O3; the FGM copositivity reduction under its stated working-set hypotheses; the first-order algebra of guarded deletion; Theorem INV; the exact FROB-TRACK and WEYL-S bounds; signed replacement determinant identities; APP, CONG and the MS78 swap bound; ADD-K; the held-row form of RELEASE-MOVE; the exact algebraic core of PD-R; Mode B's projection, conjugacy, curvature and enlarged-face PD bounds.
>
> The two Lean fixtures show that testing weak constraints one at a time—even with zero or strictly positive curvature on every single-release face—cannot certify the simultaneous-release face or local minimality. They may be cited as the mathematical limitation of the shipped one-at-a-time probe, but not as proof that the executable engine returns a false status.
>
> For groups 9–10, Lean proves, in an abstract rounding model whose laws hold for binary64 round-to-nearest-even with gradual underflow and an UNBOUNDED exponent range (no overflow), that: the rank-certificate module's outward-rounded primitives, Γ(k), the BK-DOT/BK-NRM/BK-ABS kernels, `column_norms` and `certify_sigma_min` at a4a67e874 return true bounds; `certify_rank`'s d_lo and d_hi as coded bound the distance to the range; its ‖c*‖ bound is sound only in a corrected form the code at a4a67e874 does not implement — the shipped c_hi can be negative on a valid reading; `grow_sigma`'s finite-σ update returns a true lower bound given true inputs.
>
> These results apply to the real code only for executions in which no floating-point operation overflows. Lean does not state that hypothesis, and two overflow paths of `certify_sigma_min` that still return a defined certificate are argued sound only informally. The N·η underflow terms are shown necessary. Lean also proves: the abstract BRIDGE-1/BRIDGE-2 inequalities; the REPAIR-r5 schedule (at most four rounds and three readings, ending at an accepted basis) under H-SLACK with abstract acceptance and removal rules; that an abstract r5 machine without SWAP, whose Facts A, B, C, T3 and enabledness are hypotheses, has no infinite run, has a departure in every 2n + 2|T₀| + 3 steps, and reaches a state where no guard fires; that the r5 design's labeller is a function of the terminal data whose per-label claims follow from verifier-soundness hypotheses, and that a declared-convexity report does not imply global optimality.

*Note (2026-12-13, after the groups 9–10 review; the paragraph above stands as reviewed; corrected 2026-12-18 per the groups 5–10 re-scoped review):* the sentence "Lean does not state that hypothesis" stands. FPModel.fl64 reads an overflow-aware result off the model's own fl, and fl64_eq_of_finite holds by unfolding it. Neither connects FPModel to IEEE binary64: that a finite binary64 result equals the unbounded-exponent one is a modelling premise (IEEE 754's definition of overflow), not a Lean theorem. The theorems take no no-overflow argument; the FpModel, FpSigma and FpRank docstrings state the scope. `trivialModel` proves the model inhabited. Also (2026-12-13): the `c_hi` defect is FIXED on `origin/qp-kernel` @ `61aad73a5`; `FpRank` is re-pinned there, so `certify_rank`'s `‖c*‖` bound is now proved for the shipped formula at `61aad73a5` (the sentence about `a4a67e874` remains true of that commit).

> It proves only the arithmetic skeleton of the SWAP counterexample; independent checking confirms that unrestricted round-4 SWAP makes the r4 TERM-ND false. Not formalized: general T0 sufficiency, KKT necessity and GMSW Lemma 4.5; the derivation of the machine's Facts from QP data; the implementation's refinement of the machine and executable repair completion; every floating-point verifier other than the rank-certificate pieces above; the meaning of the shipped 0.2.0 QpSecondOrder label (the Lean labeller's "declared" report has no 0.2.0 counterpart).

*Note (2026-12-13; the paragraph above stands as reviewed; the claim of this note is carried since 2026-12-14 by the reviewed paragraph on the 0.2.0 `QpSecondOrder` label below):* "the meaning of the shipped 0.2.0 QpSecondOrder label" is addressed by the r6 release labeller `QpKernelProofs.LabelR6` (group 10f; proved (statement reviewed), covered by the review at `9b02b23b6`, note of 2026-12-14 below).

*Note (2026-12-21, the two reviewed paragraphs on groups 9–10 above stand verbatim):* the sentences on the
abstract r5 machine are read as follows since `e0b4c3704`. (1) Fact C is about values: a finite set of real
numbers contains the objective's value at every stationary state in P with no blocker held, so a working set
may have a line of stationary points. For a quadratic objective, finitely many rows and a finite set of
right-hand sides, Fact C is no longer a hypothesis but proved (`qpTermModel`). Facts A, B and T3 stay hypotheses
of the abstract machine; for a quadratic program see the next note. (2) The window is `2n + 2|T₀| + 4`
consecutive steps inside a run, that is, at most `2n + 2|T₀| + 3` steps lie between two departures; it is now
stated for finite runs. (3) "Reaches a state where no guard fires" means that some finite run leads there, from
a state that satisfies the invariant and a condition `P` that the chosen steps keep. That such steps exist
(`Enabled`) is a hypothesis of the abstract machine.

*Note (2026-12-21, the active-set machine on a quadratic program; the reviewed paragraphs above stand
verbatim):* one of them lists "the derivation of the machine's Facts from QP data" among the things
that are not formalized. That was so at its review. Since then the modules `TermZero`, `TermQp`,
`TermQpReach`, `TermQpTest`, `TermQpLeast` (group 17) prove a part of it, in exact arithmetic and
for the FINITE MODE only, that is, for the exact ratio test and sides that are fixed once per epoch.
Facts A and B are proved. In a state of the method the tests for stationarity, for a THAW and for a
DELETE, from one solve with the basis, are the predicates of the machine. T3 is not proved: it can fail for the
direction of the method, also with independent active rows (`newton_departure_blocked`). Departures of length
zero take its place. No run through states of the method is then infinite if (a) all rows at a side, together
with the frozen rows, are independent at the points of the run, or (b) from some index on every step that keeps
the point obeys the least-label rule, with one label order for the deletion and for the blocker. With neither,
free choices can cycle for ever (`wheel_cycles`). If the objective is bounded below on the feasible set, a state
of the method that is not terminal has a step; a terminal state is first-order optimal. The limits: a multiplier
threshold of exactly zero; no element test in the ratio test and no skipped blocker; no capped step, no release
move and no reset inside the epoch. If a side was widened at the start of the epoch, "feasible" and
"first-order" refer to the widened problem, not to the original one. If the interval of an equality row was
widened, the machine can delete that row and the method never does. Runs of the method are then still finite
under the least-label rule (`no_infinite_run_rank`), but that they end at a first-order point is not proved.
Nothing is claimed for a mode with expanding tolerances, for rounding, or for the curvature at the end.

> For group 11, Lean proves, in exact integer arithmetic with every C++ integer operation shown to stay within its `uint32_t`/`uint64_t`/`int64_t` type and every array index in range, that the integer `ExactAccumulator` shipped at 786a41b95 (identical to the formalized 8b9280332) decodes finite binary64 words exactly, places every product of one to three factors exactly, normalizes without overflow for up to 2²⁵⁴ products, and returns the exact sign of the real sum; and that `farkas_exact_exceeds`, modelled as a dense walk over finite inputs, returns true exactly when every column with a nonzero exact coefficient has a usable needed side and the exact certificate value exceeds the threshold. Composed with Theorem F(i): when `farkas_certifies` returns true with a non-negative threshold, the QP object it was given (its box, trust region included) has no real solution of its equality, inequality and box constraints. The equivalence of the dense model with the code's sparse walk, and the finiteness of the inputs on a true result, are argued from the code, not formalized. The threshold is non-negative unless `feasibility_tol < 0` and `dual_regularization` is non-finite, which no validation is known to exclude. The tolerance-relaxed form needs the threshold to cover the exact slack term, which the rounded margin is not proved to do. Not formalized: the rounded filter, the floating-point margin, V0 validation.
>
> For the 0.2.0 `QpSecondOrder` label, a Lean model of the labeller proves that `kConvex` with basis `kStructural` (finite, exactly diagonal, nonnegative Hessian) implies positive semidefiniteness on ℝⁿ, so every exact KKT point of that QP is a global minimizer; `kIndicated` carries no guarantee — Lean exhibits KKT points labelled `kIndicated` that are not local minimizers, even with the inertia read idealized as exact; the convexity declaration never changes the modelled label; `kCertified` is sound only under an assumed verifier and has no 0.2.0 producer.
>
> For groups 12–13, Lean proves: the PO-RANK-NEED counterexamples and a Frobenius-norm perturbation bound; REP-EXIST with "nonbasic" read as "not kept basic" (the literal reading is false when `J` holds a basic slack); PO-3's row-space, null-space and right-hand-side statements (the "only if" needs independent rows); PO-1(b)'s exact monotonicity core and its floating-point form under an added halving hypothesis; exactness of one power-of-two scaling under the normal-or-zero guard, the guard's necessity, and invariance of (strict) local minimality under scaling; and, in the abstract no-overflow rounding model, that the five dropped-η terms are removable (B-H-eta for the `H_hi` bound only; S-eB-eta for defined certificates, which is every certificate the code returns). Lean refutes T-LU r5's Theorem FROB-TRACK-FP as written: when `a_lo²` underflows, `T₂` is negative and the step returns a negative `Φ′_hi` without failing. A binary64 instance using the design's computed residual bounds is confirmed numerically, not in Lean. The `c_hi` formula at 61aad73a5 is the one proved sound.

*Note (2026-12-14):* the three paragraphs above are the reviewed wording for groups 11–13
and the 0.2.0 `QpSecondOrder` labeller (faithfulness review at `9b02b23b6`, NO BLOCKER); groups
11–13 and LabelR6 are therefore marked "proved (statement reviewed)" below. Results added after
`9b02b23b6` (groups 14a onward) were UNREVIEWED at that review; groups 14–15 are covered by the
later `79475b9bb` review (next blockquote and note below).

*Note (2026-12-14, the reviewed paragraphs stand verbatim):* the "added halving hypothesis" of
PO-1(b)'s floating-point form was discharged on 2026-12-14 by the adopted concrete halving
`0.5 ×dn (bracket)`: theorems `appHalfDn_le`, `app_fp_bound_half`, `app_fp_half` (group 14d
below).

> Groups 14–15 prove the corrected conditional floating-point components in an abstract RNE, gradual-underflow, unbounded-exponent model, transferring to binary64 executions only when all relevant operations avoid overflow and run under a strict floating-point environment guard. Descent proves Claim AX, row error bounds, slope and curvature enclosures, stored-step CERT/D-FP, and dense descent under full symmetric-matrix and `hmax` hypotheses. PO-L2a and CONG remain conditional components, not complete executable proofs. No C++ descent implementation is covered yet.

*Note (2026-12-14):* the paragraph above is the reviewed wording for groups 14–15
(faithfulness review pinned at `79475b9bb`). That review's first blocking correction was that the
two result-relative laws, then added as fields of `FPModel`, narrowed the model every earlier
theorem quantifies over. The `FPModelR` isolation at `5303d13ea`, a later commit that answers it,
was not seen by that review; it is REVIEWED 2026-12-18 (groups 5–10 re-scoped review @ `ff233ad5b`:
the two laws live only in `FPModelR`, are used only in `axpy_coord_sound`, and no groups 9–14 file
mentions `FPModelR`; platform assumptions at group 15a below). Groups 14a–14l and 15a–15d are therefore marked "proved (statement reviewed)"
below, with the review's classification caveats recorded on the sections they concern:
`streamSigmaLo_sound` proves the final conversion only (group 14g); CONG-FP is a conditional
component (group 14k); `band_untied_refuted` is an abstract-model counterexample (group 14e).

*Note (2026-12-21, the reviewed paragraph above stands verbatim):* its last sentence and its overflow
scope are out of date. The C++ descent module exists (`src/qp/kernel/descent_certificate.cpp` @
`8eb564cb5`; the solver does not call it). Its formulas were compared with the transcription by
reading, and the descent test `T_hi` also by running the compiled code; no theorem is about the C++
itself. The descent test is now proved for operations on binary64 values WITH overflow (group 15c,
`OutwardOps.certified_descent_fp`, `certified_descent_of_total`); every other group-15 theorem keeps
the no-overflow scope. Also, "no groups 9–14 file mentions `FPModelR`" in the note above is not
exact: `FpModel.lean` and `CongFp.lean` name it in docstrings; no groups 9–14 theorem uses it.
The η/Γ term tables (after group 10, and group 15's) are relabelled per the review: NECESSARY
stands only where a formalized necessity witness is named; a term the proof merely consumes is
"USED BY THE PROOF (necessity not shown)". Results added after `79475b9bb`: group 16 (16a–16c) is
REVIEWED 2026-12-14 (independent review @ `cfaa2e490`; scoped re-review @ `a8b752efa`); group 17 is REVIEWED 2026-12-21 (independent statement review @ `b499bb8f1`); the value-level theorems of group 15c are REVIEWED 2026-12-21 (independent statement review @ `68a7aa137`); the statements of `TermNd` and `TermRep` in value form (groups 10b and 17) are REVIEWED 2026-12-21 (independent statement review @ `e0b4c3704`); the statements of `EntryLabels` on infinite sides (group 17) are REVIEWED 2026-12-21 (independent statement review @ `19aeef4b4`); the statements of `PricingLink` (group 17) are REVIEWED 2026-12-21 (independent statement review @ `6935fbf48`); the statements of `TermZero`, `TermQp`, `TermQpReach`, `TermQpTest`, `TermQpLeast`, `TermQpModels` and `TermQpEpochs` (group 17) are REVIEWED 2026-12-21 (independent statement review @ `f0700080c`); the statements of `TermQpRepeat` (group 17) are REVIEWED 2026-12-21 (independent statement review @ `6d639c426`); the statements of `TermQpPhaseOne` and `TermQpFront` (group 17) are REVIEWED 2026-12-21 (independent statement review @ `4c2bf643b`); the statements of `RebasisStart` (group 17) are REVIEWED 2026-12-21 (independent statement review @ `4f9695a47`); the statements of `MultiplierBound` (group 17) are REVIEWED 2026-12-21 (independent statement review @ `659b10c28`); the statements of `SlopeBound` (group 17) are REVIEWED 2026-12-21 (independent statement review @ `092a9bc3c`; `slope_split` and `least_certified`, which that reader wrote, by another automated reader on the same day); group 18 is REVIEWED 2026-12-21 (independent statement review @ `c10218270`; `RestoRadius` @ `25207d6e9`, its additions @ `e0907b7ab`; `RestoCurvature` @ `946cccb54`; `RestoReach` @ `092a9bc3c`); the statements of 2026-12-22 on the carried bound, the all-slack basis and the residual of a computed solution (groups 9, 14f and 17) are REVIEWED 2026-12-22 (independent statement review @ `c6865400d` and @ `3e761b6eb`, each part by the automated reader that did not write it); anything later is UNREVIEWED, and its heading says so (since 2026-12-18 the Lean docstrings carry no review status).

*Note (2026-12-14, the group-11 paragraph stands verbatim):* the group-11 caveat sentence "The
threshold is non-negative unless feasibility_tol < 0 and dual_regularization is non-finite, which
no validation is known to exclude" is RETIRED on the release line: as of `3834e933e` the Farkas
recheck itself fails closed on a threshold that is not `≥ 0` (NaN included) —
`src/qp/walk/walk_engine.cpp:7084`, `if (!(threshold >= 0.0)) return false;`, placed where `T` is
formed, which can only turn a certified outcome into a non-certified one, never the reverse. The
`T ≥ 0` hypothesis of `certifies_infeasible` is therefore guaranteed by the code's own refusal at
that commit; the Lean theorems are unchanged (the hypothesis is discharged by construction at
`3834e933e`). The sentence stays true of the formalized pin `8b9280332`.

## Independent review records

The authors and readers named in these records are automated; no human review is claimed.

*Added 2026-12-18.* One entry per reviewed group set: the commit the independent review read, its
date, its verdict in its own words, and a one-line digest of its per-theorem classification. A
record that carries no date is dated by the commits it falls between (the reviewed commit and the
first commit that answers it). A review covers only what existed at its commit. Review state lives
only in this README: in these entries and in the group headings and tables below, each of which
names the review commit of its group (the Lean docstrings carry no review status since 2026-12-18).

- **Groups 1–4** — independent review of `95f1d02bc`, 2026-12-13. Verdict: "CONDITIONAL PASS for
  the abstract exact-real cores; FAIL as evidence that the full rev8 design is formalized."
  Classification (27 rows): 11 FAITHFUL, 9 FAITHFUL WITH STATED CAVEAT; WEAKER THAN NEEDED (not
  proved): T6(b) for the actual evaluator, full T2 (stored-step descent), REP preserved by every
  concrete §5.5 rule, the full GMSW "delete at a minimizer", S-FP/R-FP/G-FP/B-FP/SCALE; VACUOUS OR
  MIS-STATED (rev8 statements refuted in Lean): rev8 F(ii) without ordered sides, rev8's Lemma B
  consequence. The per-theorem table below carries these classifications.
- **Groups 5–8** — independent review of `ec6cf803f`, 2026-12-13. Verdict: "CONDITIONAL PASS for
  the abstract exact-real cores; FAIL for any claim that groups 5–8 fully formalize the
  corresponding design theorems." Classification (56 rows): 30 FAITHFUL, 19 FAITHFUL WITH STATED
  CAVEAT; WEAKER THAN NEEDED (not proved as the design states it): general non-strict T0
  sufficiency, `O1_strictLocalMin` as design O1, `repair_schedule` as REPAIR-TERM(b),
  `term_nd_core`, `term_nd_swap_counterexample` (arithmetic skeleton only), `mode_b_step`; VACUOUS
  OR MIS-STATED: the design's TERM-ND (false under unrestricted SWAP). Its permitted wording, for
  groups 1–8, is the source of the first paragraph of the Permitted summary above (restated by the
  groups 9–10 review); two of its clauses for groups 5–8 are not carried there in these words: "It
  proves only conditional/counting fragments of repair termination and TERM-ND" and "General T0
  sufficiency, KKT necessity, GMSW Lemma 4.5, actual guarded-machine reachability, executable
  repair completion, and all floating-point/certificate-production forms remain unformalized." Not
  seen by this review: the answering commit `2979d21ca` (`O1_strictLocalMin_design`,
  `all_slack_certificate`, and reworded docstrings of six theorems).
- **Groups 9–10** — independent review of `f67159034`, code pin `a4a67e874`, 2026-12-13. Verdict:
  "Groups 9-10 are usable, with three blockers on the wording and one on the code."
  Classification (19 rows): 5 FAITHFUL (`chi_term_wrong_sign` "understated",
  `label_run_independent` "trivial by construction"), 12 FAITHFUL WITH STATED CAVEAT (for `FPModel`
  the caveat as then worded was MIS-STATED; for `certify_rank_sound` only `d_lo`, `d_hi`, its `c_hi`
  conjunct then being about an unshipped formula); WEAKER THAN NEEDED: `reaches_terminal`,
  `progress`, `terminal_no_step` (against the design statement); VACUOUS OR MIS-STATED against r6:
  the r5 labeller's `declared` label and its precedence read as 0.2.0 semantics; blockers B1–B3
  (model scope wording, the `c_hi` defect of `a4a67e874`, the r5 labeller's `declared`). Its permitted
  wording is paragraphs 1–4 of the Permitted summary above. Not seen by this review: `ecd88e380`
  (the B1–B3 answers, including `fl64`, `fl64_eq_of_finite` and `trivialModel`) and `d87478813`
  (`FpRank` re-pinned to `61aad73a5`, covered by the `9b02b23b6` review).
- **Groups 5–10, re-scoped** — independent review of `ff233ad5b`, 2026-12-18, scoped to what the two
  reviews above did not see: the answering commits (`2979d21ca` for groups 5–8, `ecd88e380` for
  groups 9–10), the `FPModelR` isolation at `5303d13ea`, the rank-certificate contract sheet, the relabelled error-term table and the README wording for groups 5–10. Verdict:
  SIGNOFF no; every blocker is wording, and no Lean statement is involved. Confirmed: no group 5–10
  statement changed after its review, beyond the listed additions (`O1_strictLocalMin_design`,
  `all_slack_certificate`, `fl64`, `fl64_eq_of_finite`, `trivialModel`); `certify_sigma_min_sound`
  transfers from `a4a67e874` to `61aad73a5` (only the refusal changed; the new acceptance condition
  implies the old one, and the values are unchanged); the `FPModelR` isolation is correct (the two
  laws live only in `FPModelR` and are used only in `axpy_coord_sound`, no group 9–14 file mentions
  `FPModelR`, and both laws hold for binary64 round-to-nearest-even with gradual underflow and no
  overflow); the axiom audit is clean (424 entries); this section quotes all six earlier verdicts
  and commits faithfully. Its eight blocking riders (B1–B8: the `fl64` transfer wording, the
  SUMABS-gamma and `nrm2_lo`-clamp table rows, the `FPModelR` coverage and platform assumptions, the
  TERM-ND, REPAIR-TERM-r4 and `run_sound` wording, the introduction) and eleven non-blocking riders
  (N1–N11) are applied 2026-12-18, all of them wording; blocker fixes checked 2026-12-18.
  NOT covered by this review: no builds were run; the proofs of unchanged theorems were not re-read;
  README sections beyond the cited lines were not swept; whether the recorded audit file matches a
  fresh build was not checked.
- **Groups 11–13 and LabelR6** — independent review of `9b02b23b6`, 2026-12-14. Verdict: "No
  blocker." Classification (16 rows): 6 FAITHFUL, 10 FAITHFUL WITH STATED CAVEAT, none WEAKER THAN
  NEEDED, MIS-STATED or VACUOUS; caveats N1–N8; not formalized: the rounded filter, the
  floating-point margin, V0 validation; the dense/sparse equivalence and input finiteness argued,
  not formalized. Its permitted wording is the three paragraphs for group 11, the 0.2.0 label and
  groups 12–13 above.
- **Groups 14–15** — independent review of `79475b9bb`, 2026-12-14. Verdict: "Conditional pass."
  Classification by area (11 rows): 2 Faithful (COL, the APP half, SLACK-RED, PO-6; the clamped
  `α_s` and the step facts), 6 faithful with stated caveats or conditions (the two added model
  laws; the corrected FROB-TRACK step, r1, WEYL; the BAND bounds and window; `band_untied_refuted`
  as an abstract counterexample; COP test S and B-FP; AXPY through CERT/D-FP), PO-L2a weaker than
  needed (final conversion only), CONG faithful as scalar components but weaker than the full
  executable obligation, the axiom audit clean; four blocking claim corrections. Its permitted
  wording is the groups 14–15 paragraph above.
- **Group 16** — independent review of `cfaa2e490`, 2026-12-14. Verdict: "SIGNOFF BLOCKED."
  Classification (14 theorem rows): 12 FAITHFUL, 1 FAITHFUL-WITH-WORDING (`cong_fp_constructed`),
  1 OVERCLAIM (`po_l2a_sound` as "complete executable PO-L2a"); four blocking items. Scoped
  re-review of `cfaa2e490..a8b752efa`, 2026-12-14. Verdict: "SIGNOFF: yes" — the four items
  RESOLVED, "No new blocking problem was introduced."; 11 new-item rows: 9 FAITHFUL,
  2 FAITHFUL-WITH-WORDING (`congZhi`/`congZhi_ge`, `cong_fp_constructed_stored`). Its permitted
  wording is the group 16 paragraph below.

- **Group 17** — independent statement review, 2026-12-21, in four parts with two cross-reads. It
  covers the statements at `b499bb8f1`. The readers read them at earlier commits, the last one
  `d1dafd21a`; no statement that remains has changed since it was read, and later docstring changes
  follow the readers' notes. Two parts first ended "SIGNOFF: no" (`no_bar_diverges` was too weak;
  the removals made at the entry of a solve were not counted); after one fix round all four end
  "SIGNOFF: yes". Both cross-reads of the pricing statements end "SIGNOFF: no (1 blocking finding:
  run_is_path)"; that theorem is removed at `b499bb8f1`, so no blocking finding is open. Not
  covered: the proof steps, and any C++ procedure. It gives no permitted wording.

- **Group 15c, value-level theorems** (`OutwardOps`, `landedOps` and their theorems, and
  `FPModelR.certified_descent_fp` as their corollary) — independent statement review, 2026-12-21, of
  the module and of `descent-certificate.md`. The text was read before it was committed; the
  definitions, statements and proofs at `68a7aa137` are the ones that were read, and docstrings changed
  afterwards, following the reader's notes. Verdict: "SIGNOFF: yes". Classification (18 rows): 14
  FAITHFUL, 3 FAITHFUL WITH NOTE (`NonfiniteRules`, `concealed_overflow`, the contract sheet), and one
  row for the older theorems of the module: statements unchanged. The reader also compared the
  scalar operations and the descent test with the compiled code on edge values and random inputs, and
  found no difference. Not covered: the proof steps, and the design text behind the approved
  transcription. It gives no permitted wording.

- **Groups 10b and 17, termination in value form** (`TermNd`, `TermRep`, and one docstring of
  `Transitions`) — independent statement review, 2026-12-21, with one cross-read. The three files at
  `e0b4c3704` are byte for byte the text that was read last. New against the reviews at `f67159034` and
  `b499bb8f1`: Fact C asks for finitely many stationary VALUES; the windows and the theorem on a
  deterministic rule are about finite runs; `Enabled`, `progress` and `reaches_terminal` are about the
  states with a condition `P`; `shifted_faces_infinite` and `other_steps_reachable` say more; and the
  theorems on quadratic programs are new. Verdict: first "SIGNOFF: no" twice (two docstrings, then one
  sentence of a docstring, claimed more than the theorems), after the fixes "SIGNOFF: yes"; no
  statement was found wrong. Classification at the first reading (30 rows): 22 FAITHFUL, 6 FAITHFUL
  WITH NOTE, 2 NOT FAITHFUL (docstrings only). Four statements go back to the reader.
  `stationary_values_infinite`, `qpTermModel` and `frozen_at_bound_no_run` were proposed by the reader
  (the author changed one field of `qpTermModel`); a second reader read these three before the last
  docstring changes, with the verdict "SIGNOFF: yes" (1 FAITHFUL, 2 FAITHFUL WITH NOTE). For `dependent_rows_not_enabled` only the idea is the reader's;
  the author restated and proved it, and the first reader alone read it. Not covered: the proof steps,
  this README, and any C++ procedure. It gives no permitted wording.

- **Group 17, labels at infinite sides** (`EntryLabels`, and docstrings of `Phase1Labels` and `LuCert`) —
  independent statement review, 2026-12-21, with one cross-read. New against the review at `b499bb8f1`:
  the entry reads which sides are finite; `reconcile_structural`, `reconcile_part`, `ingested_part`,
  `entry_part`, `entry_then_phase1` and `reconcile_of_part` have one more hypothesis; `reconcile_count`
  counts the variables without a finite side; `entry_example` has all sides finite; twenty theorems are new. Verdict: "SIGNOFF: yes", no blocking
  finding. Classification (28 new or changed theorems): 23 FAITHFUL, 5 FAITHFUL WITH NOTE. The text was read
  before it was committed; afterwards the reader's notes were applied in the reader's own text, and
  `EntryLabels` at `19aeef4b4` is byte for byte the version that the reader compiled with them. Two statements
  thus go back to the reader: the first two parts of `exit_relabel`, and `step_needs_side`. A second reader
  read these two and the docstrings of `keep` and `drop` in `LuCert`: "SIGNOFF: yes" (2 FAITHFUL, 2 FAITHFUL
  WITH NOTE); the two docstrings at `19aeef4b4` are the text that this reader proposed, and no other
  reader has read them. Not covered: the proof steps, this README except the table row, which the first
  reader saw as a draft, and any C++ procedure. It gives no permitted wording.

- **Group 17, the link between the two pricing models** (`PricingLink`, and the head of `PricingRestart`) —
  independent statement review, 2026-12-21, by two readers, read before it was committed. The first reader read
  the draft: "SIGNOFF: yes, with the text changes N1 and N2 applied", no blocking finding; they were applied.
  That reader wrote `endNone_without_run`, `side_split` and `passes_between`. The second reader read these three,
  `path_without_run` (shortened after the first reading), three docstrings and the texts for this README in the
  form with these changes: the four statements true, but "SIGNOFF: no (2 blocking findings)", both on wording. The
  docstrings of `passes_between` and `passes_work` spoke of every state between two events, the theorem of one;
  and two README texts left out the condition that a restart empties the ineligible set. Both are closed with the
  second reader's own words, taken over unchanged, and so are the notes on `entry_passes_work` and
  `endNone_without_run`. `PricingLink` at `6935fbf48` is byte for byte the file that this reader compiled with
  them; the code is the one that was read. This reader then read the changes in place at `76042cfea` and ended
  with "SIGNOFF: yes", on condition of two text changes: the entry for the module in `QpKernelProofs.lean`, and
  this record. Both are made in this reader's words. No other reader has seen these two texts, the four
  docstrings or the new README texts. Not covered: the proof steps, how many events return to pricing, and any
  C++ procedure. It gives no permitted wording.

- **Group 17, the active-set machine on a quadratic program** (`TermZero`, `TermQp`, `TermQpReach`,
  `TermQpTest`, `TermQpLeast`, `TermQpModels`, `TermQpEpochs`, and docstrings of `TermNd` and
  `TermRep`) — independent statement review, 2026-12-21, in steps. There were two authors, and each
  was the only reader of what the other wrote; there was no third reader. The first author wrote the
  draft, and later `budget` and `budget_least`. The second author wrote `stepZ_mu_lt`,
  `infinite_runZ_deletes`, `infinite_runZ_stalls`, `infinite_run_repZ_epoch`,
  `no_infinite_run_qp_often`, `Good.kkt_of_no_step`, the statements of `TermQpLeast`, in
  `TermQpModels` those from `dup` on, `budget_rank`, and small lemmas for these. The draft, read by
  the second author: "SIGNOFF: YES for all statements. No statement has to change", with six text
  changes. The second author's statements, without `LeastRank`, `no_infinite_run_rank` and
  `budget_rank`, read by the first: "SIGNOFF: YES", with text changes. The divided modules, their
  texts, the README texts and `budget`, `budget_least`, read by the second author: "SIGNOFF YES" for
  the texts, provided the replacements given there were applied, and "SIGNOFF YES" for the two
  statements. `LeastRank`, `no_infinite_run_rank` and `budget_rank` were written in that reading;
  the first author read them and the replacements: "SIGNOFF: YES", on condition of seven further
  text changes. They say that nothing is proved about the end of a run in which an equality row with
  a widened interval is never deleted, that all epochs have the same variables and labels, that the
  counting invariant is asked after a change of the epoch, and that only a state of the method is
  shown to have a step. All these changes were applied before the commit. The second author then
  read the seven changes and the new README texts in place at `e4ab7e2d0`: "SIGNOFF YES", on
  condition of changes to this record, the note, the heading of the group, three rows of its table
  and three rows of the table of files, which are applied in that reader's words; no other reader has
  read these. Between the steps no statement was changed; `no_infinite_run_least` and `budget_least`
  got new proofs. The modules at `f0700080c` are the files of the first author's last reading, byte
  for byte. Not covered: the proof steps, whether the method has a budget for the changes of the
  epoch and is in one of its states (`Good`) after each of them, and any C++ procedure. It gives no
  permitted wording.

- **Group 17, a re-basis attempt at the start of a solve** (`RebasisStart`) — independent statement review,
  2026-12-21, by one reader, read before it was committed. 35 theorems: 20 FAITHFUL, 15 WITH NOTE; no statement
  had to change. "SIGNOFF: yes, on condition that" four changes of text were applied in the module and in this
  README, "without them no". They say (1) every reason for which a candidate is rejected, not a repair only;
  (2) that the starts counted for the trigger are warm ones, and that a repair, which also writes the
  condition record, is not modelled; (3) what the estimate is not: a bound on the smallest singular value, from
  either side; (4) that the refactorization of the restored basis is assumed to succeed. These four and the
  smaller notes are applied in the reader's own words. `RebasisStart` at `4f9695a47` is byte for byte the file that
  this reader compiled with these words in it; the code is the one that was read. No other reader has seen them.
  Read by no reader: this record. Not covered: the proof steps, that an accepted reading lies within the limits
  assumed for it, whether a repeated factorization gives the same values, and any C++ procedure. It gives no
  permitted wording.

- **Group 17, the rule with a repeated departure** (`TermQpRepeat`) — independent statement review,
  2026-12-21, by one reader that did not write the module and that had written `TermQpLeast` and part
  of `TermQpEpochs`, on which it rests. Verdict: "SIGNOFF YES", on condition of text changes in the
  module and in the README; no statement and no proof was changed. They say that the rule is about
  the blocker as well as the deleted label, that all keys have to be kept, which form has one order
  of the labels and which one for each epoch, and what is an argument and not a theorem. They are
  applied in the reader's words; no other reader has seen them. Not covered: the proof steps, the
  other modules, and any C++ procedure. It gives no permitted wording.

- **Group 17, phase 1 in the finite mode** (`TermQpPhaseOne`) — independent statement review,
  2026-12-21, by one automated reader that did not write the module and that had written
  `TermQpLeast` and part of `TermQpEpochs`, on which it rests. Verdict: "SIGNOFF YES", on condition
  of changes in the module and in this README. `no_entry` was made more general by the reader: it
  speaks of one label, with a tolerance for each side. No other statement was changed. The texts say
  that a step at which a label becomes violated has to be counted by the number whose existence is a
  hypothesis, that the result is about one stay in phase 1, and what the end does not say about the
  original sides. They are applied in the reader's words. The author of the module has read the new
  form of `no_entry` and agrees; no other reader has seen the texts. Not covered: the proof
  steps, that the rules of the kernel supply the number, and any C++ procedure. It gives no
  permitted wording.

- **Group 17, an order that changes when a stall begins** (`TermQpFront`) — independent statement
  review, 2026-12-21, by one automated reader that did not write the module and that had written
  `TermQpLeast` and part of `TermQpEpochs`, on which it rests. Verdict: "SIGNOFF YES", on condition
  of text changes in the module and in this README; no statement and no proof was changed. They say
  that the stalls of a method may be longer than those of the proof, and that orders as the rule
  asks for exist for every run, which is an argument and not a theorem. They are applied in the
  reader's words; no other reader has seen them. Not covered: the proof steps, whether the rule
  makes a run shorter, and any C++ procedure. It gives no permitted wording.

- **Group 17, the error bound of a multiplier** (`MultiplierBound`) — independent statement review,
  2026-12-21, by one automated reader that did not write the module, read before it was committed.
  34 theorems, no statement had to change. Verdict: "SIGNOFF: yes" for the file with the reader's
  changes of comments. They say that the readings are hypotheses, which order of the operations is
  covered, that the hypothesis of `certified_iff` is not visible at run time, that `mult_scaled`
  scales the gradient too, that `slope_err_exact` has no rounding, and what the only instance does
  not exercise. `MultiplierBound` at `659b10c28` is byte for byte the file that the reader compiled
  with them; no other reader has seen them. Not covered: the proof steps, how `σ` is obtained, other
  orders of summation, overflow, and any C++ procedure. It gives no permitted wording.

- **Group 17, the error bound of a computed slope** (`SlopeBound`) — independent statement review,
  2026-12-21, by one automated reader, read before it was committed. 16 theorems; no statement had to
  change. The reader wrote the statements of `slope_split` and `least_certified`, so this verdict does
  not cover them. A second automated reader, which wrote no part of the module, has read these two at
  `092a9bc3c`: `slope_split` FAITHFUL, `least_certified` FAITHFUL WITH NOTE (labels that the rule may not
  choose have to be left out; an undecided label before the chosen one is not covered). Verdict of that
  reader: "SIGNOFF: yes". The other 14: 12 FAITHFUL, 2 FAITHFUL WITH NOTE
  (`solve_split`, `slope_err`). Verdict: "SIGNOFF: yes" for the file with the reader's changes of comments.
  They say that the list of members has to be complete, which count of products enters the reading of a
  residual, and that a row whose slack does not move still counts. `SlopeBound` at `092a9bc3c` is byte for
  byte the file that the reader compiled with them; the second reader has read them too and finds them
  right. Not covered: the proof steps, how large the residuals of a real solve are, other orders of summation, overflow, and any C++
  procedure. It gives no permitted wording.

- **Group 17, the bound of `‖B⁻¹‖_F²` from a reading by rows** (`PhiConvert`, and the events
  `freshRows` and `nucleusRows` of `LuCert`) — statement review, 2026-12-21, read before it was
  committed (`c909c3311`). Two automated authors wrote and read it: each statement was read by the
  one that did not write it, and by no other reader. First part, 5 theorems (`frobConvert_sound`,
  `streamSigmaLoGuarded_frob`, `po_l2a_phi`, `frobConvert_needs_frob`, `third_trigger_implied`): 3
  FAITHFUL, 2 FAITHFUL WITH NOTE, "SIGNOFF: yes". The notes: the order in which a column is summed,
  and a hypothesis on `σ²·Φ` that was only argued. The reader answered both with statements of its
  own. Second part, 11 theorems, the definitions `rowPhi`, `rowResidOrd` and `RowReading` and the
  two events, written by that reader and read by the author of the first part: 9 FAITHFUL, 2
  FAITHFUL WITH NOTE (`po_l2a_phi_ordered`, `refresh_rows_consistent`), "SIGNOFF: yes". The notes:
  that entries which are not stored may be left out of a sum is said in a docstring and not proved;
  the example does not say which event it uses. `refresh_invariant` keeps its text and now also
  covers the two events. The statements were compared by reading with code that is not yet part of
  the repository. Not covered: the proof steps, that the C++ performs the operations of the model,
  overflow, and any C++ procedure. It gives no permitted wording.

- **Groups 9, 14f and 17, the carried bound, the all-slack basis and the residual of a computed
  solution** (additions to `FpKernels`, `WeylFp`, `LuCert` and `MultiplierBound`) — two statement
  reviews, 2026-12-22, by two automated readers. Each part was read by the one that did not write
  it, and by no other reader. First part, read @ `c6865400d`: `weylAt`, `weylAt_sound`, the
  changed event `Refresh.Step.warm`, `Step.warm_rounded`, `Step.carried`,
  `Refresh.allSlack_order`, `all_slack_order`, `refresh_carried_consistent`, `dHat_err_eDot`,
  `absSum_ge` and `residual_ge`. Verdict: "SIGNOFF: yes (all new statements and the changed event;
  no blocking finding)". That reader had written two other events of `LuCert` (`freshRows`,
  `nucleusRows`) and part of the wording of the rule. Its two additions to this README are
  applied. It also found that the bound `ε` and the two norms of a residual need not stay
  hypotheses, and wrote the statements of the second part. Second part, read by the author of the
  first, put into the library in `3e761b6eb`: `sumSquares_bounds_any`, `nrm2Hi_any`,
  `abs_sub_le_succ`, `nrm2HiV_any`, `diff_norm`, `Step.carried_diff`, `residual_prog` and
  `refresh_carried_two`: 6 FAITHFUL, 2 FAITHFUL WITH NOTE (`diff_norm`, `Step.carried_diff`),
  "SIGNOFF: yes"; no statement was changed, but that the arithmetic model became an implicit
  argument of `Step.carried_diff`. The notes: the entries of the scaled matrix are exact numbers
  there, so a program must refuse a scaled entry that was rounded; and a place stands for one
  stored entry, so an entry stored in several parts is not covered. The docstrings of the second
  part and the proof of `refresh_carried_two` are by its reader; a third automated reader, which
  had proposed the form of `weylAt_sound`, read them on the same day: one docstring lacked the
  limit of `2²⁶` entries (`nrm2Hi_any`), now added, and that of `residual_prog` now names the
  limit on the order and that the right side is stored; otherwise they claim no more than the
  statements. The statements were compared by reading with an earlier copy of code that is not
  part of the repository. Not covered: the proof steps, that the C++ performs the operations of
  the model, overflow, and any C++ procedure. It gives no permitted wording.

- **Group 17, the window rounded inward** (`WindowInward`, and the docstring of
  `TwoSum.window_rounds_inward`) — statement review, 2026-12-22, @ `fdaba03c3`, by one automated
  reader, which wrote none of it. Verdict: "SIGNOFF" for all statements; one text was changed, the
  remark on overflow: a finite sum does not exclude an overflow inside TwoSum. That reader also
  wrote the statements and proofs for a sum that overflows, `window_up_over` and `window_lo_over`.
  They were read by the author of the module, and by no other reader: 2 FAITHFUL. They hold for
  any number `Ω` that meets the hypotheses; that `Ω` is the largest finite double is the use, not
  a premise. **Added afterwards:** `gridCeil_of_nearest_lt`, `gridFloor_add_over`,
  `gridCeil_sub_over`, and the argument on paper that no other step of TwoSum overflows; read @
  `3e98fc41c` by the first reader, which wrote none of them but had pointed out the overflow and
  the form with `e ≥ 0`: "SIGNOFF", 3 FAITHFUL, the argument right line by line and without a
  failure in all pairs of seven small formats. A run with 3.5 million pairs of large doubles,
  compared with exact fractions, agrees with it: 8484 times `s − c` overflowed, each time with the
  largest finite half-width, and no other step did; the side in the form of the module was right
  every time, and the form with `e < 0` was wrong in all 8484 cases. Compared with a design text
  that is not part of the repository. Not covered: the proof steps, that a program overflows only
  under the hypotheses, and any C++ procedure. It gives no permitted wording.

- **Group 11, a margin for row limits that depend on the point** (`MarginBox`) — statement review,
  2026-12-22, read before it was committed, by one automated reader, which wrote none of it. Its
  finding is about `certifies_no_accepted`: the theorem says what the design text cites; its
  hypotheses can be met; it speaks about the threshold that was passed, so it applies only if that
  threshold covers the weighted sum of the limits. A second automated reader, which put the module
  into the library and wrote none of these four statements, has read `certifies_no_accepted`,
  `rowLim_le`, `abs_le_box` and `rowLim_hull`: 4 FAITHFUL. They are unchanged since; the docstrings
  are by that second reader. Added by the second reader and read on the same day by another
  automated reader, which wrote none of the module: `certifies_no_accepted_weighted`,
  `margin_example`, the four values `wv_*` and the docstrings: FAITHFUL. The reason for the
  first: a row without a finite side can enter the test with weight 0 and an arbitrary side, and
  then a point that passes the row test need not satisfy the hypothesis of `certifies_no_accepted`
  on that row. The new statement assumes nothing of rows with weight 0, and the reviewed one now
  follows from it. Compared with a design text that is not part of the repository. Not covered: the
  proof steps, that a program rounds its limits and its threshold in the safe direction, and any
  C++ procedure. It gives no permitted wording.

- **Group 11, sides derived from the rows** (`DerivedBox`) — statement review, 2026-12-22, read
  before it was committed, by one automated reader, which wrote none of the statements; their author
  is automated too. 8 statements: 3 FAITHFUL, 5 FAITHFUL WITH NOTE. The notes concern docstrings,
  which the reader wrote anew; the statements and proofs are unchanged. One finding is about the
  use: `derived_excludes_tol` assumes the acceptance of every row, so it is not enough for an input
  in which a row of weight 0 stands for a side that does not exist. Compared with a design text that
  is not part of the repository. Not covered: the proof steps, that a program rounds its sides
  outwards, which rows it reads, and any C++ procedure. The new docstrings were read on the same day
  by the reader of `DerivedSteps`: they are true. If a row side was read that is not in the input of
  the test, `derived_excludes_weighted` does not apply; `DerivedSteps` has the form that does. It
  gives no permitted wording.

- **Group 11, the steps to a derived side** (`DerivedSteps`) — statement review, 2026-12-22, read
  before it was committed, by one automated reader, which wrote none of the statements. Statements
  and proofs are by the reader of `DerivedBox`, also automated. 10 statements: 8 FAITHFUL, 2
  FAITHFUL WITH NOTE; statements and proofs are unchanged. The notes:
  `derived_excludes_tol_weighted`, like `derived_excludes_weighted`, needs every row side that was
  read to be a row of the input. For an input with one side per inequality row use
  `derived_excludes_of` and `derived_excludes_tol_of`. The docstring of `derived_example` did not
  name the class of its counterexample. The module has an instance for `derived_excludes_weighted`
  only; the reader compiled small instances of the other statements, a block of two rows among
  them, which are not part of the library. Compared with a design text that is not part of the
  repository, and with the input of the verifier at `22b0d355d`. Not covered: the proof steps, that
  a program rounds its sides outwards, which rows it reads, and any C++ procedure. It gives no
  permitted wording.

- **Group 17, prices divided by column norms** (`PriceScale`) — statements and proofs by an
  automated reader of the design text, 2026-12-22; the author of that text, also automated, has
  recalculated and compiled them before they were committed. A third automated reader, which put
  the module into the library, has read `score_rows`, `score_rows_phase1`, `score_rows_phase2`,
  `score_column`, `same_best` and `violated_needed`: 6 FAITHFUL; their statements are unchanged
  since, and one of them has a new name (`violated_needed`). Added by that third reader, and read on
  the same day by a fourth automated reader, which wrote none of the module: FAITHFUL:
  `price_column` (the signs of the reduced costs for the unit of one variable, which
  `score_column` does not state), `mult_rows` as a statement of its own (it was a step in the proof
  of `score_rows`), and the docstrings. Not covered: rounding, the ratio test, tolerances, and any C++
  procedure. It gives no permitted wording.

- **Group 18** (`RestoCertificate`) — independent statement review, 2026-12-21, with one cross-read. The
  file at `c10218270` is byte for byte the text that the first reader read last. Verdict: first "no signoff"
  (2 blocking findings, both in the text at the head of the module: it equated a small `G` with
  stationarity, and left two items out of the list of what is not modelled), after the fixes "SIGNOFF:
  yes". Classification at the first reading (26 rows): 21 FAITHFUL, 5 FAITHFUL WITH NOTE. Five theorems
  were added after that reading. `small_ratio_slope`, `outside_convexRows`, `outside_valid` and
  `outside_not_feasible` were stated by the first reader and read by a second reader, which signed off
  (3 FAITHFUL, `outside_not_feasible` WITH NOTE); docstrings of the last two changed afterwards and were
  read by the first reader only. The fifth, `unweighted_countermodel`, was replaced after the second
  reader had read it: its present data were proposed by the second reader and read by the first. The
  first reader also compared the signs, the row values, the bounds and the row factors with the solver's
  code by reading. The first reader also read the README text of this group at `2334d7efb` (the same text
  as at `620766c20`), with no blocking finding, and gave two wordings, applied in `06fd7f15b`. Not
  covered: the proof steps, and any C++ procedure; no code computes the certificate yet. It gives no
  permitted wording.

- **Group 18, the rule for the radii** (`RestoRadius`) — independent statement review, 2026-12-21, by two
  readers, in three versions of the text, read before it was committed. First version (52 theorems): "SIGNOFF:
  no", 44 FAITHFUL, 6 FAITHFUL WITH NOTE, 2 NOT FAITHFUL with one cause: the two theorems on nonlinear rows
  spoke of the radii of some valid multiplier, not of one that passed the test. They were replaced by
  `Accepts.weighted_ge` and `Accepts.not_feasible`, which the first reader wrote. Second version (50
  theorems): the first reader signed off all but these two; the second reader signed off these two. Third
  version: `satisfied_row_needed` was replaced, mostly by a text of the first reader, and the second reader
  read it: FAITHFUL WITH NOTE. The second reader also read a draft of the README text for this module and found
  one sentence false: the row "the rule" did not say that the steps must end in the box. The reader's own
  sentence stands there now. `RestoRadius` at `25207d6e9` differs from the third version in three docstrings only,
  in the second reader's words, which no other reader has seen. Read by no reader: this record, the words
  "after every step that ends in the box and stays within the radii" in the row "closed form", and the entry
  for the module in `QpKernelProofs.lean`. Not covered: the proof steps, rounding, the attribution to
  Oettli and Prager (not checked against the source), whether the rule chooses good radii, and any C++
  procedure. It gives no permitted wording.

- **Group 18, the curvature bound** (`RestoCurvature`) — independent statement review, 2026-12-21, by two
  readers, in three versions of the text, read before it was committed. First version (18 theorems): "SIGNOFF:
  yes", 15 FAITHFUL, 3 FAITHFUL WITH NOTE. Second version (19 theorems): the first reader had written
  `loss_le_free` and the last parts of `line_refused` and `cap_not_covered`, for the row multiplier `1`; the
  second reader read these three: 1 FAITHFUL, 2 FAITHFUL WITH NOTE, signed off. The first reader signed off
  the rest. Third version: these two last parts hold for every row multiplier, in a form that the second
  reader wrote and the first reader read: FAITHFUL WITH NOTE, "SIGNOFF: yes". `RestoCurvature` at `946cccb54`
  differs from the third version in the docstrings of these two theorems only, by the words of that note,
  which no other reader has seen. The first reader found the draft of the README row right; the row was then
  extended. Read by no reader: this record; the additions to the row (for which steps the bound and the costs
  hold, "a bound for a possible later check, not part of the rule above", "`m = 0` only if `H` is", the
  sentence on the examples, and in the last column `loss_le_curvCost`, the symmetry of `H` and "yet"); the
  entry for the module in `QpKernelProofs.lean`. Not covered: the proof steps, rounding, the choice of `m`, of the radii and of the
  remainder bound, and any C++ procedure; none uses this bound yet. It gives no permitted wording.

- **Group 18, additions to the rule for the radii** (`RestoRadius`: a changed Jacobian, and the rounded test) —
  independent statement review, 2026-12-21, by one reader, read before it was committed. 11 theorems and the
  structures `RoundedTest`, `RoundedTest.Bounds` and `RoundedTest.Sound`: 10 FAITHFUL, 1 WITH NOTE, "SIGNOFF:
  yes". The note is on `radius_down_countermodel`: the reader calls it RULE-LEVEL, the author LOGICAL
  COUNTERMODEL. The author's label stays, because the rule rounds the radius up and the example shows that this
  hypothesis is needed; the reader's remark on radii `≤ 0` was added to the docstring. This is the only
  difference between the text that was read and `e0907b7ab`; the code is the same. The earlier statements of the
  module are unchanged. The sign-off names the statements and the structures; it does not mention the two new
  results and the changed limits in the head of the module. Read by no reader: the README text for these
  additions, this record, and the added remark in its place. Not covered: the proof steps, how code computes numbers with these properties, errors in
  the evaluation of the rows and the Jacobian, and any C++ procedure. It gives no permitted wording.

- **Group 18, one distance for the rule for the radii** (`RestoReach`) — independent statement review,
  2026-12-21, by one automated reader that did not write the module, read before it was committed. 13
  theorems: 10 FAITHFUL, 3 FAITHFUL WITH NOTE (`Reach.far`, `Accepts.reach`, `reach_example`); no statement
  had to change. Verdict: "SIGNOFF: yes" for the file with the reader's changes of comments. They say that
  the stored threshold is a little larger than 1/100, that there is one reference size for all columns, where
  the claim comes from if the reference size is reported, and that the example does not choose its columns as
  the rule does. `RestoReach` at `092a9bc3c` is byte for byte the file that the reader compiled with them. A
  second automated reader has read these changes, not the module, and finds them right. The reader also compared the theorems with the written rule for the computed
  distance, by reading. Not covered: the proof steps, a reference size per column, that code computes numbers
  with the assumed properties, overflow, and any C++ procedure. It gives no permitted wording.

## Contract sheets

*Added 2026-12-14. Review state as documents, per sheet: `rank-certificate.md`: its groups 9–10
claims reviewed 2026-12-18, the rest not; `descent-certificate.md`: reviewed 2026-12-21, before the
review's notes were applied and its code pin was completed; the other sheets not independently
reviewed as documents. Each sheet's status line states the review state of the claims it cites.* One sheet per standalone module, written from the reviewed wording and the
theorem tables: what is proved, under which hypotheses, and what the code must guarantee for the
hypotheses to hold. They are the C++ header-comment contracts and test-oracle checklists for the
Linux implementations.

- [`contracts/rank-certificate.md`](../contracts/rank-certificate.md)
- [`contracts/descent-certificate.md`](../contracts/descent-certificate.md)
- [`contracts/exact-farkas-recheck.md`](../contracts/exact-farkas-recheck.md)
- [`contracts/cong-curvature.md`](../contracts/cong-curvature.md) — CONG-FP (added 2026-12-14,
  G16 review fix round); the PO-L2a / rF rows are a section of `rank-certificate.md`.

## Files

| File | Design | Content |
|---|---|---|
| `Farkas.lean` | §5.4.3, §11 T6 | Form A verifier (exact), Theorem F(i), T6(a), corrected F(ii), F(ii) counterexamples |
| `Descent.lean` | §5.5, §11 T2 (exact part) | Lemma D, the four-branch step rule and its properties |
| `RankCert.lean` | §5.2, §11 T1, T3, T4, T5 | Theorems S, R, G, Lemma B, Lemma B consequence counterexample |
| `Inertia.lean` | §5.5 (REP, INV-H), §11 T8 | Inertia invariant in subspace and eigenvalue form, REP transitions |
| `TerminalOptimality.lean` | T-CC §1–§4, §6 items 2–4, 9 | Critical cone, T0 necessity at an assumed KKT point, T0s equivalence, GMSW (2.2), O1, O2, O3, one-at-a-time release counterexamples, Lemma KKT-DEC and the two driver claims |
| `FgmCopositive.lean` | T-CC §1, §3.2 O4, §3.4; §6 item 7 | FGM Theorem 3.6, existence of `Y`, T0 sufficiency under FGM A2/A3/A5 |
| `VecNorm.lean`, `RankRepair.lean` | T-LU r4 §1, §2.1–2.3, §5 | Theorem INV, `σ_min ≥ 1/‖B⁻¹‖_F` and its `√m` looseness, FROB-TRACK exact identity, WEYL-S, REP-DET, REP-LU, conditional/counting fragments of REPAIR-TERM-r4: the potential (a) and the reading-schedule fragment of (b) |
| `Transitions.lean`, `ModeB.lean` | T-R2 r4 §3, §5, §6, §7 | APP, CONG + MS78 (22) swap bound, ADD-K, RM, I5, PD-R core, TERM-ND core and the arithmetic skeleton of its counterexample; the gradient part of MB (i) and MB (ii)-(iv) |
| `FpModel.lean`, `FpBulk.lean`, `FpKernels.lean`, `FpNecessity.lean` | code `fp_outward` @ `a4a67e874` | Binary64 model with unbounded exponent (no-overflow executions), outward primitives, `Γ(k)`, BK-DOT/NRM/ABS, `N·η` necessity witnesses, R-FP `c_hi` wrong-sign term |
| `FpSigma.lean` | code `rank_certificate` @ `a4a67e874` | S-FP as implemented: serial dot error bounds, the components of `η_hi` and `ξ_hi`, `columnNorms_sound`, `certify_sigma_min_sound` (group 9c) |
| `FpRank.lean` | rev8 §5.2; code `rank_certificate` @ `61aad73a5` | Theorems R, G in coordinates; `certify_rank_sound` for the shipped `c_hi`, `grow_sigma_sound` (group 10a) |
| `TermNd.lean` | T-R2 r5 §§3–4 | the r5 machine without SWAP: measure decrease, no infinite run, the departure window, a deterministic rule stops, reaching a terminal state, and finitely many stationary values of a quadratic (group 10b); for the machine on a quadratic program see the `TermQp` files |
| `Bridge.lean` | T-R2 r5 §7 | BRIDGE-1, BRIDGE-2 and its monotonicity in `σ` (group 10c) |
| `Label.lean` | T-R2 r5 §1.3 | Theorem LABEL for the r5 design labeller: per-status and per-second-order-label claims under verifier soundness, `declared_counterexample` (group 10e) |
| `LabelR6.lean` | r6 spec §1 | the 0.2.0 release labeller `QpSecondOrder` (`labelR6`): per-label claims, `kStructural` positive semidefiniteness, the `kIndicated` counterexamples, irrelevance of the declaration (group 10f) |
| `ExactAcc.lean` | §11 T6(b), code `exact_sum` @ `8b9280332` | binary64 decoding and the integer `ExactAccumulator`: exact placement, no integer overflow, exact sign (groups 11a–11b) |
| `FarkasExact.lean` | §5.4.3, §11 T6(b), code `walk_engine` @ `8b9280332` | `farkas_exact_exceeds` decides the exact certificate; composition with Theorem F(i) (group 11c) |
| `MarginBox.lean` | two-phase kernel rules | a threshold with which that certificate excludes every point of the box that passes a row test whose limit depends on the point (group 11c) |
| `DerivedBox.lean` | two-phase kernel rules | finite sides derived from the rows, for every point that passes the row test, and the certificate over the derived box (group 11c) |
| `DerivedSteps.lean` | two-phase kernel rules | from one row or one block to such a side; the certificate for a threshold that covers the tolerance only (group 11c) |
| `Obligations.lean` | r5 PO B1, T-R2 r5 §1.2 | PO-RANK-NEED counterexamples and the Frobenius-norm perturbation bound (group 12) |
| `FpEta.lean` | code `rank_certificate` @ `61aad73a5` | The five dropped-`η` mutants: gap lemma, `nrm2_hi` floor, per-entry `θ` errors, each reading sound without its term (group 13a) |
| `PoR5.lean` | PO (r5), T-LU r5 §5.1, T-R2 r5 | REP-EXIST, PO-3, PO-1(b) (group 13b) |
| `PoScale.lean` | PO-SCALE, T-R2 r5 §7 rule SCALE | power-of-two scaling exactness, scale invariance of local minimality (group 13c) |
| `FrobTrackFp.lean` | T-LU r5 §3.3 | FROB-TRACK-FP transcribed; refuted (group 13d) |
| `InertiaStationarity.lean` | T-CC §6 item 8; GMSW §2.4, Lemma 3.2 | First-order half of the deletion guard: descent after a wrong-signed deletion, the Z2 premise, INV-H under the full guard |
| `FrobTrackFpFix.lean` | T-LU r5 §3.3, decided 2026-12-14 | the corrected FROB-TRACK-FP step, sound (group 14b) |
| `R1Fp.lean` | T-LU r5 §3.5/PO-L1, decided 2026-12-14 | rung r1's corrected conversion `(m /up σ) /up σ` (group 14c) |
| `BandFp.lean` | T-LU r5 §3.2/§3.4 | BAND-FP parts (i), (ii) + the untied-(ii) refutation (group 14e); PO-L2a streamed `σ_lo` conversion (group 14g); PO-L2a's streaming prefix invariant composed with the final conversion (group 16a); the errata-G16-guarded conversion and the concrete residual with its diagonal `fl(dot − 1)` (group 16c) — a CONDITIONAL SCHEMA over row-level reading contracts; no C++ rF implementation is proved |
| `WeylFp.lean` | PO-WEYL-FP, decided 2026-12-14 | the executable WEYL-S bound, sound against `weyl_s` for every positive scale factor not above the exact one (group 14f) |
| `CopFp.lean` | T-CC r4 §3 test S | the sign enclosure with the adopted divisor guard (group 14h) |
| `BLemmaFp.lean` | rev8 §5.2 B-FP, code `RC.cpp:379-416` @ `61aad73a5` | `pivot_body`'s `d_lo_B` is a valid distance bound (group 14i) |
| `CongFp.lean` | PO-1(a) CONG-FP | the mode-A swap curvature bound, sequential-division form (group 14k); `e_y` constructed from `ν_Sβρ_π` and an upward ℓ1 aggregation of BK-DOT errors (group 16b); the errata-G20 `fl(ŷ_q + 1)` enclosure for `z_hi` (group 16c) — a CONDITIONAL SCHEMA, requiring the external `λ_lo ≥ 0` guard; no C++ CONG implementation is proved |
| `G16Models.lean` | PROCESS rules 4–5 | consistency models for the group-16 headline theorems; the unguarded PO-L2a conversion's negative `σ_lo` (LOGICAL COUNTERMODEL) (group 16c) |
| `DescentFp.lean` | dense design §5.5, approved transcription 2026-12-14 | the descent certificate in FP: AXPY/Claim AX (group 15a); line-model bounds (group 15b); CERT + D-FP, no-overflow and on binary64 values with overflow (group 15c); computed step-rule inputs, `α_s` refuted + guarded (group 15d) |
| `LowRankFp.lean` | code `low_rank.cpp`, the rows of `descent_certificate.cpp` | rounding bounds of the rows of `g + H x` and `H d`, `H = S + U Θ Uᵀ − V Vᵀ`, no overflow |
| `PhaseOneArith.lean` | two-phase kernel rules | counting bounds, tolerance headroom, a 1-norm lower bound on `σ_min`, round-to-nearest lemmas (group 17) |
| `Phase1RT.lean` | two-phase kernel rules | one phase-1 iteration: the ratio test, the breakpoint search, the per-call box (group 17) |
| `SnapBox.lean` | two-phase kernel rules | a crossed pair within tolerance is snapped to one point; the window around the centre is ordered (group 17) |
| `TwoSum.lean` | two-phase kernel rules | TwoSum is exact on the 53-bit grid with gradual underflow and no overflow; an inhabitant of `FPModelR` on that grid (group 17) |
| `WindowInward.lean` | two-phase kernel rules | the trust-region window with its sides rounded inward on that grid (group 17) |
| `PhiConvert.lean` | two-phase kernel rules | a reading by approximate inverse rows bounds `‖B⁻¹‖_F²` without the dimension as a factor (group 17) |
| `LuCert.lean` | two-phase kernel rules | signed slack reduction, a lower bound on `σ_min` from triangular factors, the all-slack basis, the refresh rule (group 17) |
| `RepairInput.lean` | two-phase kernel rules | with slacks selected first, a repair round removes structural columns only (group 17) |
| `KernelTerminal.lean` | two-phase kernel rules | the guard for a skipped blocker, multipliers of a snapped variable, infeasibility over a larger box (group 17) |
| `MultiplierBound.lean` | two-phase kernel rules | the error bound of a computed multiplier, in exact arithmetic and in the rounding model; the residual of a computed solution (group 17) |
| `SlopeBound.lean` | two-phase kernel rules | the error bound of the computed slope of the sum of infeasibilities, in the rounding model (group 17) |
| `TermRep.lean` | two-phase kernel rules | termination across basis repairs, with countermodels and two small quadratic programs (group 17) |
| `TermZero.lean` | two-phase kernel rules | the active-set machine with departures of zero length, also across repairs (group 17) |
| `TermQp.lean` | two-phase kernel rules | that machine on a quadratic program with fixed sides: Facts A and B, no infinite run with independent active rows (group 17) |
| `TermQpReach.lean` | two-phase kernel rules | if the objective is bounded below, a state of the method that is not terminal has a step; terminal states of the method are first-order optimal for the sides of the epoch (group 17) |
| `TermQpTest.lean` | two-phase kernel rules | the tests from one solve with the basis are the predicates of the machine (group 17) |
| `TermQpLeast.lean` | two-phase kernel rules | finite runs under a least-label rule, with fixed sides and an exact ratio test (group 17) |
| `TermQpEpochs.lean` | two-phase kernel rules | finite runs under a least-label rule across changes of the epoch; that the changes are finitely many is a hypothesis (group 17) |
| `TermQpModels.lean` | two-phase kernel rules | countermodels and small runs (group 17) |
| `TermQpRepeat.lean` | two-phase kernel rules | finite runs, with fixed sides and an exact ratio test, when the least-label rule is used only after the key of a departure has repeated at the same point (group 17) |
| `TermQpPhaseOne.lean` | two-phase kernel rules | phase 1 in the finite mode: one stay is finite if the other changes of the epoch are finitely many, which is a hypothesis; what its end says about feasibility (group 17) |
| `TermQpFront.lean` | two-phase kernel rules | finite runs under the repeat rule when the order of the labels changes, but not within a stall, in both phases; that the changes of the epoch are finitely many is a hypothesis (group 17) |
| `ResetModel.lean` | two-phase kernel rules | re-entries to phase 1 are bounded by the reset schedule (group 17) |
| `Phase1Labels.lean` | two-phase kernel rules | label moves of phase 1, the number of superbasics, pricing passes (group 17) |
| `EntryLabels.lean` | two-phase kernel rules | labels at the entry of a solve, completion of the basis, the reduced re-basis (group 17) |
| `RebasisStart.lean` | two-phase kernel rules | a re-basis attempt at the start of a solve: comparison, restoration, trigger, work (group 17) |
| `PricingRestart.lean` | two-phase kernel rules | one pricing pass that starts again on new factors: bounds on restarts and solves (group 17) |
| `PricingLink.lean` | two-phase kernel rules | a run of the pricing pass as a path of the label model; direction solves and label rules over a sequence of passes (group 17) |
| `PriceScale.lean` | two-phase kernel rules | prices divided by column norms: a common factor of all rows, and the unit of one variable (group 17) |
| `DriftModel.lean` | two-phase kernel rules | the drift protocol, the drift checks and the exit answer as one machine (group 17) |
| `RestoCertificate.lean` | l1 feasibility restoration | what the multipliers of a restoration certify about the constraint violation: a lower bound on the linearised violation within a box and radii, its transfer to scaled rows, exclusion of feasible points for convex rows, and the limits of the certificate (group 18) |
| `RestoRadius.lean` | l1 feasibility restoration | a candidate rule that bounds the linearised l1 violation from below with row multipliers alone: closed form with radii and distances to the bounds, a ladder of multipliers, what acceptance means, a changed Jacobian, what a rounded evaluation has to satisfy, and examples of its limits (group 18) |
| `RestoReach.lean` | l1 feasibility restoration | one distance for the rule of `RestoRadius`: what it excludes, longer steps, how far an exact solution is, and its computed form (group 18) |
| `RestoCurvature.lean` | l1 feasibility restoration | a lower bound on the l1 violation of nonlinear rows from the Hessian of the rows: costs per column, a diagonal-dominance choice, and examples (group 18) |
| `DualLimits.lean` | code `dual_limits.cpp`, `terminal_caps.cpp` | what the dual test says of a point that passes, the cap of the driver, and how large the rounding bound may be (group 19) |
| `ReleaseLedger.lean` | code `release_ledger.cpp` | a phase releases finitely many labels (group 19) |
| `DescentSearch.lean` | code `second_order_release.cpp` | the step along negative curvature, what "none found" says of one label, the end that is returned (group 19) |

The permitted wording above covers groups 1–8 (faithfulness reviews of groups 1–4 and 5–8), groups
9–10 (independent review at `f67159034`, with a 19-row per-theorem classification; see Independent
review records above), groups 11–13 and
LabelR6 (reviewed at `9b02b23b6`), and groups 14–15 (reviewed at `79475b9bb`).

## Per-theorem classification

Groups 1–4 — reviewed @ `95f1d02bc` (2026-12-13; Independent review records). Classifications are
those of that independent faithfulness review (CONDITIONAL PASS for the abstract exact-real cores). FAITHFUL = the Lean statement is the design's exact statement. FAITHFUL WITH STATED
CAVEAT = faithful under the caveat listed. REFUTED = a design statement shown false by a proved
counterexample.

| Lean name | Design | Classification | Caveat |
|---|---|---|---|
| `theoremS` | §5.2 Theorem S | FAITHFUL | — |
| `theoremR1`, `theoremR2`, `theoremR3` | §5.2 Theorem R | FAITHFUL | `c` arbitrary; R3 for any `c*` with `A c* = P a` |
| `theoremG_sq`, `theoremG` | §5.2 Theorem G | FAITHFUL WITH STATED CAVEAT | explicit `σ ≥ 0`; hypot form `σs/√(σ²+s²)` |
| `sigmaLB_of_grown`, `sigmaLB_mono` | §5.2 (after G-FP) | FAITHFUL WITH STATED CAVEAT | abstract monotonicity; actual pin matrices not instantiated |
| `lemmaB` | §5.2 Lemma B | FAITHFUL | `σ > 0` |
| `lemmaB_consequence` | §5.2 (after B-FP) | FAITHFUL | cite only the corrected bound `d* ≥ τ(1 − ‖a‖/2)` |
| `lemmaB_consequence_counterexample` | §5.2 (after B-FP) | FAITHFUL; REFUTES rev8's consequence | rev8's `d* ≥ τ/2` is false for `1 < ‖a‖ ≤ 1.01` (liveness loss: BAND, not a false INDEPENDENT) |
| `theoremF_i` | §5.4.3 Theorem F(i) | FAITHFUL WITH STATED CAVEAT | exact-real Form A only, not the decoder/accumulator routine |
| `T6a` | §11 T6(a) | FAITHFUL | over `ℝ` rather than an arbitrary ordered field; `ρ ≥ 0` not needed |
| `theoremF_i_posed` | §5.4.3 F(i), "the QP as posed" | FAITHFUL WITH STATED CAVEAT | V0 validity and the finite-width evaluation not modelled |
| `theoremF_ii_corrected` | §5.4.3 F(ii), corrected | FAITHFUL WITH STATED CAVEAT | requires ordered PROCESSED sides `l'_j ≤ u'_j` |
| `theoremF_ii_counterexample_certified`, `theoremF_ii_counterexample_not_certified` | §5.4.3 F(ii) | FAITHFUL; REFUTE rev8 F(ii) as written | V0 does not reject `l > u` |
| `farkas_completeness_needs_nonempty_box` | (not claimed by rev8) | — | Farkas completeness would also need `l ≤ u` |
| `lemmaD_identity`, `lemmaD_bound` | §5.5 Lemma D | FAITHFUL | `H` symmetric |
| `lemmaD_a_*`, `lemmaD_b_*`, `lemmaD_c_*`, `lemmaD_d*` | §5.5 Lemma D (a)–(d) | FAITHFUL WITH STATED CAVEAT | D(b) tail and D(c) on `α ≥ 0` (the `_needs_nonneg` lemmas show why) |
| `stepRule`, `stepRule_nonneg`, `stepRule_zero_toBlocker`, `stepRule_certified`, `stepRule_branch_d`, `stepRule_unbounded` | §5.5 step rule | FAITHFUL WITH STATED CAVEAT | under `StepInputs.Admissible`, including `κ_lo > 0 ⇒ α_c ≥ 0` |
| `stepRule_descent` | §5.5 + Lemma D | FAITHFUL WITH STATED CAVEAT | ideal real step `x + αd`, true slope/curvature bounds assumed |
| `atMostOneNonpos_of_posDef_hyperplane`, `AtMostOneNonpos.mono`, `Rep.invH` | §5.5 INV-H proof (a), (b); §11 T8(a), (b) | FAITHFUL | — |
| `Rep.delete`, `Rep.add`, `Rep.reimpose`, `Rep.append`, `invH_after_delete_then_add` | §5.5 IC2–IC4; §11 T8(c) | FAITHFUL WITH STATED CAVEAT | abstract subspace transitions only; no reachability theorem |
| `posDefOn_sup_conj` | §5.5 IC4 case 2 (append) | not named in the review's table; covered through `Rep.append` | the lemma behind `Rep.append`: `H` symmetric, positive definite on `R`, `d` `H`-conjugate to `R`, `dᵀHd > 0` ⇒ positive definite on `R + span{d}`. Stated thus at the reviewed commit `95f1d02bc` and unchanged since; the review states exactly this content for `Rep.append` (FAITHFUL WITH STATED CAVEAT) but does not list the lemma by name |
| `card_nonpos_eigenvalues_le_one_iff`, `reducedHessian_isSymmetric`, `atMostOneNonpos_reduced_iff`, `invH_iff_reducedHessian`, `Rep.reducedHessian_nonpos_le_one` | §5.5 INV-H (eigenvalue wording) | FAITHFUL | reduced Hessian = compression `P_N H|_N` (`ZᵀHZ` for orthonormal `Z`) |
| `delete_while_carried_breaks_invH` | §5.5 deletion guard | FAITHFUL | shows the guard is necessary |

### T-CC (group 5) — proved; reviewed @ `ec6cf803f` (2026-12-13), re-scoped review @ `ff233ad5b` (2026-12-18)

The QP is `min cᵀx + ½xᵀHx`, `a_iᵀx = b_i` (`i ∈ E`), `a_iᵀx ≥ b_i` otherwise, `H` symmetric and not
assumed semidefinite; papers cited by number: GMSW (Gill–Murray–Saunders–Wright, SIAM Review 33,
1991), FGM (Forsgren–Gill–Murray, SIAM J. Matrix Anal. Appl. 12, 1991).

| Lean name | Design / paper | Verdict | Caveat / added hypotheses |
|---|---|---|---|
| `q_add_sub`, `crit_iff` | T-CC §1 | proved | the critical cone is defined literally; `crit_iff` is its `μ`-free form |
| `curv_nonneg_of_localMin`, `not_localMin_of_negcurv` | T-CC §1 T0 (⇒); §6 item 4 | proved | KKT is a hypothesis (KKT necessity itself is not proved) |
| `curv_pos_of_strictLocalMin`, `strictLocalMin_of_curv_pos`, `strictLocalMin_iff` | T-CC §1 T0s | proved, both directions | no added hypothesis (compactness of the unit sphere of the closed feasible-direction cone) |
| `strictLocalMin_of_pd_on_null` | GMSW (2.2); T-CC §6 item 2 | proved | multipliers outside `P` allowed; `P` need not contain `E` |
| `O1_strictLocalMin_design` | T-CC §3.2 O1 | proved | GMSW (2.2) with `P = W`; idle active rows outside `W` need no positive multiplier |
| `O1_strictLocalMin` | strict-complementarity variant | proved | STRONGER hypothesis than design O1 (every active inequality, idle ones included, has `μ > 0`) |
| `O2_strictLocalMin` | T-CC §3.2 O2, exactly as stated | proved, TRUE as stated | `t > 0` is not used; A2 not needed |
| `O3_globalMin` | T-CC §3.2 O3; §6 item 3 | proved | `H ⪰ 0` on the whole space |
| `one_at_a_time_release_insufficient` | T-CC §4; FGM §2.5 | proved | `min −x₁x₂` on `[0,1]²`: KKT with zero multipliers, each single-release face has `pᵀHp ≡ 0`, `(t,t)` gives `−t²`; not a local minimizer |
| `single_release_positive_but_not_min` | T-CC §4 second fixture | proved | `H = [[1,−2],[−2,1]]`, `x ≥ 0`: each single release sees positive curvature; not a local minimizer |
| `kkt_perturbed` | T-CC §3.1 Lemma BW; §6 item 1 | proved | `x` satisfies the non-working rows; `μ̃ ≥ 0` off `E`, supported on `W` |
| `kkt_model_decrease`, `kkt_nonascent_of_curv_nonneg` | T-CC §4 Lemma KKT-DEC; §6 item 9 | proved, TRUE | `H` need not be symmetric |
| `strict_min_can_ascend` | T-CC §4 (second claim) | proved, TRUE | `q(d) = −d − ½d²`, `|d| ≤ Δ`, `1 < Δ < 2`, `d = −Δ` |
| `fgm_3_6_sufficient` | FGM Theorem 3.6 (⇐), Lemmas 3.2–3.5; T-CC O4 | proved | A2 NOT used; `H` semidefinite (not definite) on `null(A_W)` suffices |
| `fgm_3_6_necessary`, `Y0_crit` | FGM Theorem 3.6 (⇒), Lemma 3.2 | proved | uses A2 |
| `fgm_3_6` | FGM Theorem 3.6 | proved (equivalence) | A2, KKT with multipliers on `W`, `Y` per FGM (3.1)/(3.2), `H ⪰ 0` on `null(A_W)` |
| `exists_Y` | FGM (3.1)/(3.2) | proved | under A3 + A5 (non-vacuity of `fgm_3_6`) |
| `localMin_of_curv_nonneg_fgm` | T-CC §1 T0 (⇐) | proved under FGM A2, A3, A5 | the general T0 sufficiency is OPEN here (below) |

**Remaining targets (T-CC, group 5).**
- **MATHLIB-DEPENDENT:** T0 sufficiency in general (`KKT ∧ pᵀHp ≥ 0 on C ⇒ local minimizer` without
  FGM A3/A5). Missing ingredient: a polyhedral Hoffman-type bound (`dist(p, C) ≤ K·Σ_{μ_i>0} a_iᵀp` on
  the feasible cone), equivalently the Minkowski–Weyl theorem for polyhedral cones. The strict case
  (T0s) and the FGM case do not need it.
- **MATHLIB-DEPENDENT:** KKT necessity (a local minimizer of a linearly constrained QP is a KKT
  point): needs matrix/LP Farkas.
- Both rest on the same missing theorem. The pin (Mathlib 2026-11-16) and master as of 2026-12 have
  only the DualFG scaffolding (`Geometry/Convex/Cone/DualFinite.lean`, 2026) with no FG ↔ DualFG
  (Minkowski–Weyl) theorem, no Hoffman bound and no matrix Farkas; this machinery is deliberately NOT
  built here (decision: no dependency and no port now). **Re-check pointer:** at the next Mathlib pin
  bump, check upstream for `PointedCone.fg_iff_dualFG` (the `DualFinite.lean` scaffolding landed 2026
  with no equivalence theorem as of master 2026-12); if still absent, a merged Apache-2.0
  ordered-field Minkowski–Weyl exists in yuma-mizuno-lean/Mei (PR 44, built on TauCeti+Mathlib) and
  could be ported by vendoring the single theorem chain with attribution and a `notices/` entry —
  statements would need our own faithfulness scrutiny.
- The strict FGM form (strict local minimizer ⇔ `Θ` strictly copositive), Lemmas COP and SHIFT, and FGM
  Lemmas 4.3–4.5 (T-CC §6 items 5–6).

### GMSW deletion guard, first-order half (group 6) — proved; reviewed @ `ec6cf803f` (2026-12-13), re-scoped review @ `ff233ad5b` (2026-12-18)

| Lean name | Design / paper | Verdict | Caveat / added hypotheses |
|---|---|---|---|
| `multipliers_unique` | GMSW (2.4) "since A has full row rank, μ is unique" | proved | independent working rows |
| `zero_mult_release_stationary`, `zero_mult_release_unique` | GMSW §2.4 strategy Z2; T-CC §6 item 8 | proved | releasing `μ_s = 0` keeps `x` stationary, other multipliers unchanged |
| `not_stationary_after_delete` | GMSW §2.4 case 2 | proved | `μ_s ≠ 0`, independent rows |
| `exists_dual`, `exists_release_dir` | GMSW §2.4 ("`Ap = γe_s` compatible") | proved | independent rows |
| `release_slope`, `delete_descent_step` | GMSW §2.4 (descent display); T-CC §6 item 8 | proved | the step is the ideal real point `x + αp` |
| `finrank_rowNull_erase_le` | GMSW Lemma 3.2 (dimension part) | proved | — |
| `delete_full_guard` | GMSW §2.4 "delete only at a minimizer", Lemma 3.2; T-CC §6 item 8 | proved | full guard = nothing carried (`N = R`) ∧ stationary ∧ `μ_s < 0`; REP stays abstract |

Remaining (group 6): GMSW Lemma 4.5 (an intermediate iterate reached after a deletion is stationary
only with a positive definite reduced Hessian) needs GMSW's intermediate-iterate model (I1–I3, Lemmas
4.1–4.4) and is not formalized.

### T-LU r4 rank side (group 7) — proved; reviewed @ `ec6cf803f` (2026-12-13), re-scoped review @ `ff233ad5b` (2026-12-18)

| Lean name | Design | Verdict | Caveat / added hypotheses |
|---|---|---|---|
| `theoremINV`, `theoremINV_band` | T-LU §2.1 Theorem INV (a)–(c) | proved, TRUE as written | (c) is stated for every `σ ≤ σ_min(B)`, which includes `σ_min` |
| `vn_le_frob_inv`, `sq_mul_frobSq_inv_le` | T-LU §1 (`σ_lo = 1/√Φ_hi ≤ σ_min`; `√m` looseness) | proved | — |
| `frob_track_det`, `frob_track_nonsingular_iff` | T-LU §2.2 FROB-TRACK (`B′` nonsingular iff `α_j ≠ 0`) | proved | `B` nonsingular; `det B′ = det B·α_j` |
| `frob_track_identity` | T-LU §2.2 FROB-TRACK exact identity | proved, TRUE as written | `B` nonsingular, `α_j ≠ 0`; the floating-point form is out of scope |
| `weyl_s` | T-LU §2.3 Theorem WEYL-S | proved, TRUE as written | `ρ_s`, `γ_s` any positive lower bounds of the ratios (the minima included); `ε ≥ ‖E‖₂` as an operator bound |
| `rep_det`, `rep_det_abs_example_1/2` | T-LU §5.1 Lemma REP-DET and its two sign examples | proved | — |
| `rep_lu` | T-LU §5.1 Lemma REP-LU | proved (`det B′ = ±det B[P̄,J̄]`) | "LU with nonzero pivots ⇒ nonsingular nucleus" is left as the hypothesis on `det` |
| `repair_potential` | T-LU §5.3 REPAIR-TERM-r4 (a) | proved (conditional) | assumes each non-INDEPENDENT round removes a NONEMPTY set; that needs `Ψ_t ≥ 1`, i.e. the all-slack basis always reads INDEPENDENT |
| `repair_schedule` | T-LU §5.3 REPAIR-TERM-r4 (b), reading-schedule fragment ONLY | proved, WEAKER than (b) | at most 3 readings; no round 4, all-slack basis, removal rule or re-entry bound |
| `all_slack_certificate` | T-LU §3 rung exact, round 4 | proved | `‖(−I)⁻¹‖_F² = m` |

Not formalized from T-LU: Corollary COL, Lemma SLACK-RED, the floating-point forms (FROB-TRACK-FP,
INV-FP, r1, PO-L1, PO-L2), and REP-DET's remark that `q` nonbasic slacks with nonsingular `G` always
exist. *(2026-12-14: the REP-DET remark is now `rep_exist`, group 13b; Corollary COL is now
`corollary_col`, group 14a; Lemma SLACK-RED is now `slack_red`, group 14j; FROB-TRACK-FP's
corrected step is group 14b, BAND-FP groups 14e/14g, the r1 conversion group 14c.)*

### T-R2 r4 transition side (group 8) — proved; reviewed @ `ec6cf803f` (2026-12-13), re-scoped review @ `ff233ad5b` (2026-12-18)

| Lean name | Design / paper | Verdict | Caveat / added hypotheses |
|---|---|---|---|
| `theoremAPP`, `theoremAPP_pos_iff` | T-R2 §5.2 Theorem APP | proved, TRUE | `λ′ > 0 ⇔ λκ > ‖c‖²` needs `λ > 0` (as stated: `H ≥ λ > 0`) |
| `track_cong` | T-R2 §5.2 Theorem CONG | proved | `λ ≥ 0` |
| `ms22_basic_value`, `ms22_coord`, `ms22_inverse` | MS78 §3.3.2 eq. (22); T-R2 §5.2 | proved | `y_q ≠ 0`; (22) re-derived: `G⁻¹x` = `x` with entry `q` replaced by `−yᵀx`, so `Z̄ = ZG`; `G⁻¹ = I − e_q(y + e_q)ᵀ` |
| `msGinv_norm_le`, `swap_sigma_min`, `swap_lambda` | T-R2 §5.2 swap bound `λ′ = λ/(1 + ‖y + e_q‖)²` | proved, TRUE as written | `λ ≥ 0`, `y_q ≠ 0` |
| `add_k_vanish`, `add_k_general` | T-R2 §3 Lemma ADD-K | proved | "`a` independent of the rows defining `F`" as "`a` does not vanish on `F`" |
| `release_move` | T-R2 §3 Lemma RM, held-row form | proved | `A_W` read as all held rows `W ∪ T` (confirmed by T-R2 r5, the design note's section 0, kept outside the repository): `p` vanishes on `(W ∪ T) ∖ J` |
| `temporaries_only_leave_by_thaw` | T-R2 §3 invariant I5 | proved | over the table's effect column (START excluded) |
| `pd_r_core` | T-R2 §5.1 PD-R, the algebra after Rump 2006 Thm 2.3 / Cor. 2.4 | proved (exact algebra only) | Rump's eigenvalue bound and the `Δ` monotonicity are ASSUMED; Rump's FP theorem is not formalized |
| `term_nd_core` | T-R2 §6 Theorem TERM-ND (counting core of the proof) | proved | needs the window condition "a departure within every `B+1` steps" |
| `term_nd_swap_counterexample` | T-R2 r4 §6 Theorem TERM-ND | arithmetic skeleton of the refutation | checks the guard numbers of an alternating SWAP run; not a formal guarded run (independently confirmed that the design statement is false; r5 removes SWAP) |
| `mode_b_step` | T-R2 §7 Theorem MB (i), gradient part | proved, WEAKER than MB (i) | no `r₂`, shifted right-hand sides, feasibility or KKT predicate |
| `mode_b_conjugacy`, `norm_dh_sub_dt_le` | T-R2 §7 Theorem MB (ii) | proved | `η ≥ 0`; `d̃` is the orthogonal projection of `d̂` onto `F` (the doc's `d̂ − A⁺(Ad̂)`) |
| `mode_b_curvature` | T-R2 §7 Theorem MB (iii) | proved | `H` symmetric |
| `mode_b_consequence`, `app_scalar` | T-R2 §7 Theorem MB (iv) | proved | `κ_lo ≤ d̂ᵀHd̂ − ηδ(2‖d̂‖+δ)`; gives `fᵀHf ≥ λ′(‖r‖² + β²)` for `f = r + βd̃` |

Not formalized from T-R2: Theorem C′ and SYM, the transition system's `no_growth_without_cert` and
`invariant_preserved` (I1–I4), PO-1 to PO-6, and a corrected TERM-ND (counting SWAPs).

### Floating-point layer, against the code (group 9) — proved; reviewed @ `f67159034` (code `a4a67e874`, 2026-12-13), re-scoped review @ `ff233ad5b` (2026-12-18)

Formalized against `origin/qp-kernel` @ `a4a67e874` (`fp_outward.{h,cpp}`, `rank_certificate.{h,cpp}`),
not the design text. The model `FPModel` is **binary64 round-to-nearest-even with gradual underflow
and UNBOUNDED exponent** (Higham's model (2.8)); four of its fields are false for real binary64 once
overflow exists, so every theorem here applies to the code **only for executions in which no
floating-point operation overflows** — a modelling premise (IEEE 754's definition of overflow), not
a Lean theorem: no theorem takes a no-overflow argument, and `fl64_eq_of_finite` holds by unfolding
`fl64` without connecting `FPModel` to binary64. The model is inhabited (`trivialModel`).
Its fields: the standard model with an absolute underflow term and exact-underflow addition (the
PRECONDITIONS `FpEnvGuard` establishes: round-to-nearest, FTZ/DAZ cleared), monotone rounding,
Claim OUT, one-ulp sizes of `succ`/`pred`, `succ(0) = η`, `pred(v) = −succ(−v)`, and the
representability of the constants the code relies on. Each primitive's docstring transcribes the
code line it models.

| Lean name | Code | Verdict | Notes |
|---|---|---|---|
| `addUp_ge` … `sqrtDn_le` | `FO.cpp:104-113` | proved | Claim OUT instances |
| `gammaUp_bounds` | `FO.cpp:115-121` | proved | `γ_k ≤ Γ(k) ≤ 2⁻²⁰` for `k ≤ 2²⁶` |
| `flSum_lower`, `flSum_upper`, `flSum_abs`, `θ_le_gam` | the `s += q` loops | proved | first addition into `0.0` is exact |
| `eDot_ge` | `FO.cpp:129-131` (BK-DOT) | proved | — |
| `nrm2Hi_ge`, `nrm2Lo_le`, `sumSquares_bounds`, `nrm2_sound` | `FO.cpp:133-180` (BK-NRM) | proved | `nrm2Lo_le` covers the clamped form only; that the two clamps in `nrm2_lo` are not needed for the inequality is argued, not proved (they prevent NaN) |
| `sumSquares_bounds_any`, `nrm2Hi_any`, `abs_sub_le_succ` | the same loops, `succ` | proved | [ADDED 2026-12-22; REVIEWED 2026-12-22, independent statement review @ `3e761b6eb`] the bounds of the sum of squares, and the upper bound of `nrm2_hi`, for any list of at most `2²⁶` reals, so also for entries rounded outward; `sumSquares_bounds` keeps its statement and is now a corollary; `succ(\|fl(x − y)\|)` bounds `\|x − y\|` |
| `sumAbsHi_ge` | `FO.cpp:182-188` (BK-ABS) | proved | — |
| `eDot_needs_eta`, `nrm2Hi_needs_eta` | `FO.cpp:130, 140` | proved: the `N·η` terms are NECESSARY | given `fl(η/4) = 0` (true in binary64) |
| `dotFl_err`, `dotFl_sub_one_err` | `RC.cpp:191-215` | proved | `K`-term dot `≤ Γ(K')·Σ|ab| + Kη`; diagonal of `Ĝ` costs `K + 1` |
| `frob_le_xiF`, `frob_E_le_eB`, `frob_D_le_eG`, `vn_X_le_xiHi`, `schur_test` | `RC.cpp:216-244` | proved | the components of `η_hi`, `ξ_hi` |
| `columnNorms_sound` | `RC.cpp:152-175` | proved | `‖a_k‖ ≤ ν_k`, `‖A‖_F ≤ α_F` |
| `certify_sigma_min_sound` | `RC.cpp:181-253` (S-FP) at `a4a67e874`; transfers to `RC.cpp:191-269` at `61aad73a5` (only the refusal changed: the new acceptance condition implies the old one, values unchanged) | proved | defined ⇒ `σ_lo‖w‖ ≤ ‖Aw‖`; hypotheses: entries of `X̂` finite doubles (no hypothesis on `A`'s entries), `m·m, n·m, n + 1 ≤ 2²⁶` (else `Γ` is NaN and the code is undefined), `α_F ≥ ‖A‖_F`, no overflow in the execution. CAVEAT: two overflow paths still return a defined certificate and are not covered — a `+∞` second arm of `xi_hi`'s `min`, and the final `div_dn` returning `pred(+∞) = DBL_MAX`; both sound by monotonicity, argued, not formalized; the code at `61aad73a5` argues the second cannot arise (`RC.cpp:261-263`) |
| `chi_term_wrong_sign` | `RC.cpp:310-312` | proved: UNSOUNDNESS, found REACHABLE by the independent review | if `σ_lo²` underflows, `mul_dn(σ, σ) = −η` and `g_hi /up (σ ×dn σ)` is negative; a valid reading with `c_hi < 0` was exhibited numerically and reproduced on the C++ (not a Lean theorem); fixed at `61aad73a5` |

### Group 10 (T-R2 r5, T-LU r5, code R-FP/G-FP) — proved; reviewed @ `f67159034` (2026-12-13), re-scoped review @ `ff233ad5b` (2026-12-18); the LabelR6 rows @ `9b02b23b6`; the TermNd rows REVIEWED 2026-12-21 (independent statement review @ `e0b4c3704`)

*(2026-12-14: the LabelR6 rows of this table — `labelR6`, `labelR6_sound`, `structural_psd`,
`structural_symm`, `convex_kkt_globalMin`, `indicated_not_localMin_vacuous`,
`indicated_not_localMin_weak`, `declaration_irrelevant`, `optimal_declared_unverified`,
`declared_counterexample` — are proved (statement reviewed), covered by the review at
`9b02b23b6`; the rest of group 10 is covered by the review at `f67159034` and the re-scoped review
at `ff233ad5b`; the `FpRank` re-pin to `61aad73a5` by the review at `9b02b23b6`.)*

*(2026-12-21: the five TermNd rows, from `TermModel.Step` to `qpTermModel`, are covered by the statement
review @ `e0b4c3704`, which replaces the earlier reviews for them.)*

| Lean name | Design / code | Verdict | Caveat / added hypotheses |
|---|---|---|---|
| `coordR1`, `coordR2`, `coordR3`, `ls_min`, `coordG`, `pencil_mono` | rev8 §5.2 Theorems R, G restated in coordinates | proved | `c*` = any solution of the normal equations `Aᵀ(a − Ac*) = 0`; `d* = ‖a − Ac*‖ = min_c ‖a − Ac‖` |
| `certify_rank_sound` | code `rank_body` RE-PINNED to `origin/qp-kernel` @ `61aad73a5` (`RC.cpp:279-347`; `c_hi` at `RC.cpp:333-335`) | proved | `c_hi` is the code's formula at `61aad73a5`, `c₂ +up ((G_hi /up σ) /up σ) +up (e_r /up σ)` — the `a4a67e874` defect (`σ ×dn σ`, `chi_term_wrong_sign`, reachable) is FIXED there; transcription re-checked operation by operation against `61aad73a5`; the fix's added `positive_finite_all` refusals only narrow valid outputs. `d_lo`, `d_hi` unchanged from `a4a67e874`. Hypotheses: `a`, `ĉ` finite doubles (no hypothesis on `A`'s entries), `n, m + 1 ≤ 2²⁶`, finite `0 < σ ≤ σ_min(A)` (the `m = 0`, `σ = +∞` branch not modelled), `κ ≥ 0` bounding column norms, `α_F ≥ ‖A‖_F`. Conclusions: `d_lo ≤ ‖a − Ac‖` for all `c`, `d* ≤ d_hi`, `‖c*‖ ≤ c_hi` |
| `grow_sigma_sound`, `certify_rank_grow_sound` | code `grow_body` (`RC.cpp:355-375` at `61aad73a5`), finite-`σ` branch | proved | needs only `d_lo ≤ d*`, `‖c*‖ ≤ c_hi`, `0 < σ ≤ σ_min(A)`; with the corrected `c_hi` the checks `d_lo > 0`, `c_hi ≥ 0`, `σ_new > 0` are liveness filters; under the `a4a67e874` formula `c_hi ≥ 0` was LOAD-BEARING |
| `bridge1` | T-R2 r5 §7 BRIDGE-1 | proved, TRUE | `A_W = [B_W S_W]` after a column permutation |
| `bridge2`, `bridge2_scalar` | T-R2 r5 §7 BRIDGE-2 | proved, TRUE as written | `ν ≥ 0` not needed |
| `bridge2_mono` | T-R2 r5 §7 (monotonicity in `σ`) | proved | `0 ≤ σ' ≤ σ` |
| `RepairRule.run_sound`, `run_potential`, `round_card_lt`, `nonempty_of_not_accepted` | T-LU r5 §5.2–5.3 REPAIR-TERM with H-SLACK | proved | the REPAIR-r5 schedule (at most four rounds, ending at an accepted basis; three readings by the shape of run) under H-SLACK with abstract acceptance and removal rules; round 4 = all-slack and certified exactly; `D ≤ m_s` is only the trivial cardinality bound, and the re-entry pass is not modelled. Hypotheses: H-SLACK (`accepted ∅`), removal sets are subsets, and nonempty for a basis that is not accepted [CHANGED 2026-12-21, group 17]. B.8's N4 transition out of the all-slack state is outside REPAIR (not modelled) |
| `TermModel.Step`, `step_measure_lt`, `no_infinite_run`, `no_self_step` | T-R2 r5 §4 TERM-ND-r5 (route 2: `μ ∈ ℕ⁵` decreases at every step) | proved, TRUE as stated given the encoding | machine: MOVE-to-blocker, MOVE-to-minimizer, ADD (exchange internal, X2), THAW-APPEND, APPEND, merged THAW-MOVE/DELETE-MOVE; no SWAP; START not a step; rule C priorities as guards, free choice within a class (the runs of every deterministic tie rule are runs of the machine). Facts A, B, T3 are conditions on the steps, Fact C a model field in value form: a finite set of real numbers contains `q` at every stationary state in P with no blocker held; the stationary points may be infinite in number. Invariant `\|W ∪ T\| ≤ n` with a held blocker new and fitting (Fact B); a carried direction is created only by a departure, never by ADD |
| `run_window`, `no_infinite_run_core`, `deterministic_run_finite` | T-R2 r5 §4 Corollary (route 1, `term_nd_core` window) | proved with exactly `B = 2n + 2\|T₀\| + 3`: every `B + 1` consecutive steps inside a finite run contain a departure | potential `Φ = (2(n − \|W ∪ T\|) − b) + 4\|T\| + 2c + (1 − [s = 0 ∧ b = 0])`; uses `\|T\| ≤ \|W ∪ T\|` and "ADD never creates a carried direction". No bound on the length of a run. `deterministic_run_finite`: a rule that depends only on the abstract state and may stop does stop after finitely many steps; that its last state is terminal is not claimed. A degenerate instance with runs of every even length: `stairs_rule_run` |
| `concrete_window` | T-R2 r5 §3 X3 / §4 (`2B + 1` concrete steps) | proved, for finite concrete runs: at most `2B + 1` concrete steps lie between two departures | re-basis = concrete step with abstract state fixed, never two in a row |
| `terminal_no_step`, `progress`, `reaches_terminal` | T-R2 r5 §4 terminal description | proved, WEAKER than the design's termination statement | the `Enabled` hypothesis (T2, T3, Fact B existence) is assumed, but only at states with a condition `P` that the chosen steps keep. For a quadratic program `P` should say: feasible, on the face of the working set, the rows of `W` and `T` linearly independent, a held blocker active and independent of them. `Enabled` is proved for two small quadratic programs (`lineQP_enabled`, `model_enabled`, with `lineQP_reaches` and `model_reaches` as results), and, with fixed sides, for every quadratic program whose objective is bounded below on the feasible set, if at every feasible point all rows at a side are independent together with the frozen rows and every temporary is strictly between its sides (`enabled_of_licq`, group 17); the directions chosen there are not those of the method. Without independent rows it can fail (`dependent_rows_not_enabled`). With a variable frozen at its bound there may be no run to a terminal state at the solution (shown for one start, `frozen_at_bound_no_run`). Terminal predicates are abstract, multipliers and curvature being the candidate predicates; the exact guards and inertia control are not modelled |
| `qModel_eq_of_faceStationary`, `stationary_values_finite`, `stationary_values_infinite`, `qpTermModel` | Fact C for a quadratic objective | proved for symmetric `H` of any sign | a quadratic has one value on the stationary points of a face; finitely many rows and a finite set `S` of right-hand sides give finitely many stationary values, and the finiteness of `S` cannot be dropped. `qpTermModel` (a definition) is the machine's model of a quadratic program with Fact C proved; its `done` in K and the candidate predicates are free. That the test the method makes in state P means this `done`, for a right-hand side in `S`, is proved in exact arithmetic for the states of the method, with sides that are fixed during the epoch and an exact ratio test (`method_test_iff_done`, `Good.mem_R`, group 17); with a minimum step the right-hand side can leave the set of the sides and the start values, and then it is false (`minimum_step_rhs_outside`). A shift computed during the epoch and outside `S` is not covered |
| `status_sound`, `report_sound`, `label_sound_every_run` | T-R2 r5 §1.3 Theorem LABEL (ii) for the r5 DESIGN labeller (NOT the 0.2.0 release: r6 has no `declared`, its `kIndicated` is one inertia read), split per review A.1 into `Status` and `Report` | proved | `optimal` ⇒ KKT assumes a SOUND first-order verifier — not the meaning of the shipped `kOptimal`; `QP(r)` = perturbed by the computed residuals (r6's "by the reported tolerances" not yet identified with it); verifier soundness is the hypothesis `TerminalData.Sound` (floating-point verifiers not formalized); certified curvature sound only with certified rank; Farkas = Form A exact on the decoded system (decoder not formalized). Claims: `optimal` ⇒ KKT of `QP(r)`; `infeasible` ⇒ decoded system infeasible; `certifiedStrict` ⇒ KKT ∧ strict local min of `QP(r)`; `certifiedLocal` ⇒ KKT ∧ local min; `convex` ⇒ `H ⪰ 0` ∧ (KKT ⇒ global min); `declared` ⇒ declaration recorded ∧ (if `H ⪰ 0`, KKT ⇒ global min); `indicated` ⇒ the indicated verdicts held (no QP claim); F8 statuses, `unverified`: none |
| `label_run_independent`, `status_claim_bearing_indep_stop` | T-R2 r5 §1.3 Theorem LABEL (i) | proved | the recorded stop reason selects only among claim-free statuses; `label_run_independent` is trivial by construction and says nothing about the implementation |
| `certified_needs_rank`, `optimal_kkt` | T-R2 r5 §1.3 Corollary; row F5 | proved | |
| `labelR6`, `labelR6_sound` | r6 spec §1 (0.2.0 RELEASE labeller `QpSecondOrder`, precedence `kCertified > kConvex > kIndicated > kUnverified`) | proved | `kCertified` ⇒ `x` is a local minimizer of the QP as perturbed by the reported tolerances, UNDER a verifier-soundness hypothesis (no 0.2.0 producer); `kConvex` ⇒ the stored `H` is `kStructural`, `H ⪰ 0` on `ℝⁿ`, and every KKT point of any QP with this `H` is a global minimizer; `kIndicated` ⇒ only that the inertia read agreed; `kUnverified` ⇒ nothing; the declaration is never read |
| `structural_psd`, `structural_symm`, `convex_kkt_globalMin` | r6 §1 `kStructural` basis | proved | exact entries (a NaN entry is outside the real model) |
| `indicated_not_localMin_vacuous`, `indicated_not_localMin_weak` | r6 §1 `kIndicated` | proved: `kIndicated` does NOT imply local minimality, even at a KKT point and with the read idealized as exact PD on `null(A_W)` | vacuous case: dead-point QP, face with no free variable and no row; weak case: `posDiagQP`, PD on a nontrivial face with a weakly active constraint |
| `declaration_irrelevant`, `optimal_declared_unverified` | r6 §1 declared convexity | proved | the declaration never changes the label (only `hessian_declared_convex`); a KKT point with a (false) declaration is `kUnverified` |
| `declared_counterexample` | T-R2 r5 table 1.2 row F2 "under the declaration" | **REFUTED as stated** (review A.1 right) | one-variable `q = −x²/2` |
| `indicated_no_first_order` | review A.1 (indicated report and F1) | review right for the report type; under the r5 labeller F1 comes from status `optimal` | |

Error terms, classified (restated 2026-12-13 after the Linux mutation runs; relabelled 2026-12-14
per the `79475b9bb` review). Each row says exactly one of: **NECESSARY TERM** (dropping it breaks
soundness — kept ONLY where a formalized necessity witness is named), **USED BY THE PROOF
(necessity not shown)** (the proof consumes the term; no formalized witness that dropping it breaks
soundness), **LOOSE COEFFICIENT** (the term is needed; its constant has slack), **REMOVABLE**
(soundness holds without it); one row is **UNSETTLED** (the evidence does not decide it). "Lean" = settled by a Lean theorem; "argued" = a paper argument
below, not yet in Lean; "Linux" = mutation evidence (empirical, not a formalized witness).

| Term | Verdict | Basis |
|---|---|---|
| `e_dot`'s, `nrm2_hi`'s `N·η` (`FO.cpp:130, 140`) | NECESSARY TERM | Lean (`eDot_needs_eta`, `nrm2Hi_needs_eta`) |
| `nrm2_lo`'s two clamps | REMOVABLE for soundness (they prevent `NaN`) | argued (`FpKernels.lean`, the `nrm2Lo_le` docstring); `nrm2Lo_le` covers the clamped form only (in Lean `√` of a negative is `0`; in binary64 it is NaN) |
| `sum_abs_hi`'s factor `(1 +up Γ(N))` (SUMABS-gamma) | UNSETTLED: the mutant survives the oracle tests; the factor is needed for the BK-ABS bound itself (`sumAbsHi_ge`) | Linux (the mutant survives every oracle test; dropping the factor trips a liveness refusal). Against removal at the kernel level (argued, not a Lean witness): summing `[1, 2⁻⁵³, 2⁻⁵³, 2⁻⁵³]` serially gives `1`, and `succ(1) = 1 + 2⁻⁵² < 1 + 3·2⁻⁵³`, so the absolute-sum bound without the factor is unsound; `sumAbsHi_ge` uses the factor |
| `e_r`'s `Γ(m+1)` | USED BY THE PROOF (necessity not shown); its constant is LOOSE | Lean shows only the slack in the constant (`θ_{m+1} ≤ γ_{m+1} ≤ Γ`), not that the term is needed |
| `e_r`'s `κ_A·c₁` | USED BY THE PROOF (necessity not shown by a formalized witness); its coefficient is LOOSE (`α_F·c₂`-type bounds also valid) | Linux (R-er-kappa killed, 32 oracle violations `d_hi < d*` — empirical necessity evidence, not a Lean witness); the earlier "valid, slack" meant the constant, not the term |
| `e_r`'s `(mη)√n` (R-er-eta) | REMOVABLE (proved, every input; no case split needed) | Lean, group 13a (`rhat_err_le_eRNoEta`, `certify_rank_sound_eRNoEta`): `ν_a ≥ √(nη)` (floor) and `(Γ(m+1) − θ_{m+1})·√(nη) ≥ (1 + θ)·mη√n/2` |
| `G_hi`'s `Γ(n)·α_F·ρ_hi` | USED BY THE PROOF (necessity not shown); LOOSE COEFFICIENT (`‖|A|ᵀ|r̂|‖ ≤ ‖A‖_F‖r̂‖`) | relative rounding of `ĝ` (argued; the proof consumes it) |
| `G_hi`'s `(nη)√m` (R-G-eta) | REMOVABLE (proved) | Lean, group 13a (`gHi_noEta_sound`, `certify_rank_sound_gHiNoEta`): either `(Γ(n) − θ_n)·α_F·ρ_hi` covers the term, or `‖Aᵀr̂‖ ≤ α_F ρ_hi < √(mη) ≤ nrm2_hi(ĝ)` (floor) |
| B-FP `H_hi`'s `(nη)√m` (B-H-eta) | REMOVABLE for the bound `‖Aᵀp‖ ≤ H_hi` (proved) | Lean, group 13a (`hHi_noEta_sound`), the R-G-eta argument with `p`, `ν_p`; the rest of B-FP (`piv_lo`, `d_lo_B`) is not formalized |
| S-FP `e_B`'s `(mη)√(nm)` (S-eB-eta) | REMOVABLE for DEFINED certificates (proved) | Lean, group 13a (`frob_E_le_eBNoEta_or`, `certify_sigma_min_sound_eBNoEta`): either the gap covers it, or `α_F ξ_F < 2⁻⁹⁰⁰`, `|B̂_il| ≤ 2⁻⁸⁹⁸`, `|fl(dot_kk − 1)| ≥ (1 − u)(1 − 2²⁸η)`, `e_G ≥ Γ(n+1) ≥ 2u`, so `g_F + e_G ≥ 1` and the mutant's `η_hi ≥ 1` (undefined) |
| S-FP `e_G`'s `2nmη` (S-eG-eta) | REMOVABLE (proved, unconditional) | Lean, group 13a (`frob_D_le_eGNoEta`, `certify_sigma_min_sound_eGNoEta`): the identity term gives `(Γ(n+1) − θ_{n+1})·√m ≥ (u²/2)·√m ≥ (1 + θ)·nmη/2` |
| `d_lo`'s `ρ_lo` (not `ρ_hi`) | USED BY THE PROOF (necessity not shown — the direction is what the proof consumes; no theorem covers a `ρ_hi` variant) | `d_lo ≤ ‖r̂‖ − …` needs a lower bound on `‖r̂‖` |
| `c_hi`'s `(G_hi /up σ) /up σ` | USED BY THE PROOF (necessity not shown) (`R3`'s `‖Aᵀr̂‖/σ²`); no product needs a sign | Lean (`certify_rank_sound` consumes it) |
| `grow_body` checks `d_lo > 0`, `c_hi ≥ 0`, `σ_new > 0` | REMOVABLE for soundness with the corrected `c_hi` (liveness); `c_hi ≥ 0` was load-bearing at `a4a67e874` | Lean (`grow_sigma_sound` has no such hypotheses) |

*(2026-12-14)* The five η verdicts are now Lean theorems (group 13a below, since reviewed at
`9b02b23b6`); the rows above say "proved" with the theorem names.

### Group 13a (the five dropped-`η` mutants) — proved (statement reviewed @ `9b02b23b6`)

Against `origin/qp-kernel` @ `61aad73a5` (`rank_certificate.cpp`), same model and no-overflow scope as
groups 9–10. Each mutant is modelled as the code with the underflow term AND the `add_up` adding it
deleted, every other operation unchanged (the mutant sources were not available here; this is the
reading of "drop the term"). No hypothesis beyond the unmutated soundness theorem's is added.

| Lean name | Code / argument | Verdict | Notes |
|---|---|---|---|
| `pow_quad`, `gap`, `gap_nonneg` | gap lemma | proved | `k(k+1)u²/4 ≤ Γ(k) − θ_k` for `1 ≤ k ≤ 2²⁶` (constant `c = 1/4`) |
| `nrm2Hi_floor`, `nrm2HiV_floor` | `nrm2_hi_from_sumsq` (`FO.cpp:133-141`) | proved | `√(s + Nη) ≤ nrm2_hi(s, N)` for `s ≥ 0` |
| `dotFl_err_θ`, `dotFl_sub_one_err_θ`, `rhatF_err_θ`, `hhatF_vn_err_θ` | per-entry errors | proved | `θ_K Σ|p| + (1 + θ_K)Kη/2` (before loosening to `Γ`) |
| `rhat_err_le_eRNoEta`, `certify_rank_sound_eRNoEta` | R-er-eta, `RC.cpp:317-318` | REMOVABLE, every input | the whole reading (`d_lo`, `d_hi`, `c_hi`) with the mutant `e_r` |
| `vn_AT_le_gNoEta`, `gHi_noEta_sound`, `certify_rank_sound_gHiNoEta` | R-G-eta, `RC.cpp:320-322` | REMOVABLE | the whole reading with the mutant `G_hi` |
| `hHi_noEta_sound` | B-H-eta, `RC.cpp:405-408` | REMOVABLE for `‖Aᵀp‖ ≤ H_hi` | `p` finite doubles, `ν_p = nrm2_hi(p)`; B-FP's `piv_lo`, `d_lo_B` not formalized |
| `frob_D_le_eGNoEta`, `certify_sigma_min_sound_eGNoEta` | S-eG-eta, `RC.cpp:237-239` | REMOVABLE, unconditional | |
| `frob_E_le_eBNoEta_or`, `certify_sigma_min_sound_eBNoEta` | S-eB-eta, `RC.cpp:234-236` | REMOVABLE for DEFINED certificates | the dichotomy: bound holds or `g_F + e_G ≥ 1` |
| `rank_core`, `sigma_core`, `etaHiOf_ge`, `eRNoEta_le`, `gHiNoEta_le`, `abs_entry_le_frob`, `eB_numbers` | factoring | proved | `certify_sigma_min_sound` now ends by `sigma_core` (statement unchanged) |

### Group 13b (round-5 obligations REP-EXIST, PO-3, PO-1(b)) — proved (statement reviewed @ `9b02b23b6`)

Statements from `r5-proof-obligations.md` (PO) with T-LU r5 §5.1 and T-R2 r5 (`PoR5.lean`).

| Lean name | Obligation | Verdict | Notes / added hypotheses |
|---|---|---|---|
| `rep_exist` | REP-EXIST (T-LU r4/r5 §5.1, remark after REP-DET) | proved | `q` distinct rows `f(b)`, none the slack row of a column OUTSIDE `J` (a slack that stays basic), with REP-DET's signed `G = Z_JᵀC_sel`, `C_sel = [−e_{f(b)}]`, nonsingular. "Nonbasic" read as "not kept basic"; equals "nonbasic in `B`" when `J` holds no slack column |
| `rep_exist_literal_counterexample` | REP-EXIST, literal reading | **literal reading FALSE when `J` contains a basic slack** | `B = [−1]`, `J` = its column: every slack is basic in `B`. Harmless if `J` is structural (REPAIR removes structural columns) |
| `po3_span_eq` | PO-3 | proved | `a = Σ c_i r_i`, `c_j ≠ 0` ⇒ exchanging row `j` for `a` keeps the row space; no independence needed |
| `po3_span_eq_iff`, `po3_only_if_needs_indep` | PO-3, "the precise coefficient condition" | proved: IFF `c_j ≠ 0` for INDEPENDENT rows `W ∪ T`; the "only if" is FALSE for dependent rows | the r5 machine's held rows are independent (Fact B) |
| `po3_null_iff`, `po3_curv_iff` | PO-3, `R`, `λ` unchanged | proved | the null space, and every statement quantified over it (e.g. `H ⪰ λ`, `H ≻ 0` on it), is unchanged |
| `po3_affine_eq`, `po3_rhs_iff_active` | PO-3, the new right-hand side | proved | the affine sets coincide iff `β_a = Σ c_i b_i` (old set nonempty); at a point of the old set that is `aᵀx = β_a`, the activity `C_feas` certifies (exactly; the tolerance form is not modelled) |
| `appMin_eig`, `appMin_rayleigh` | PO-1(b) | proved | `appMin = ½(λ + κ − √((λ − κ)² + 4c²))` is an eigenvalue of `[[λ, −c], [−c, κ]]` and bounds its quadratic form from below (the smaller one) |
| `appMin_mono_lam`, `appMin_mono_kappa`, `appMin_anti_abs` | PO-1(b) exact core | proved, TRUE | nondecreasing in `λ`, `κ`; nonincreasing in `|c|` (via `√(x² + C)` 1-Lipschitz) |
| `app_fp_bound`, `app_fp`, `app_fp_sq` | PO-1(b) APP-FP | proved | `λ_lo ≤ λ`, `κ_lo ≤ κ`, `c_hi ≥ ‖c‖`, `δ ≥ |λ_lo − κ_lo|`, `sq ≥ δ² + 4c_hi²` (`app_fp_sq`: the design's up-rounded squares qualify). ADDED HYPOTHESIS: the final `½·` is exact or rounded down (`h ≤ x/2`). In binary64 halving is exact unless `x` is an odd multiple of `η`; there round-to-nearest can round UP by `η/2`, covered by the at-least-`η` slack of the preceding `−dn` — a property of binary64 the abstract model does not state, so that case is not proved here |

### Group 13c (PO-SCALE) — proved (statement reviewed @ `9b02b23b6`)

PO (r5) PO-SCALE and T-R2 r5 §7 rule SCALE (`PoScale.lean`).

| Lean name | Statement | Verdict | Notes / added hypotheses |
|---|---|---|---|
| `IsDbl`, `isDbl_of_decode` | the finite doubles in `ExactAcc`'s decode form | definition | `±m·2^e`, `m < 2⁵³`, `−1074 ≤ e ≤ 971`; every finite word decodes to one. The converse (every such triple is some word's value) is standard and NOT formalized |
| `pow2_mul_isDbl`, `fl_pow2_mul` | PO-SCALE (a) | proved | a double times `2^k` whose result is zero or normal (`≥ 2⁻¹⁰²²`) and finite (`< 2¹⁰²⁴`) is a double; one correctly rounded multiplication is then exact (`fl_pow2_mul` needs the model's `rep` to contain the doubles — an added hypothesis, true of binary64). A chain of multiplications is exact when EVERY intermediate passes the guard (the review's point) |
| `pow2_mul_needs_guard` | PO-SCALE (a), the guard | proved: the guard is NECESSARY | `(2⁵² + 1)·2⁻¹⁰⁷⁴` halved is no double |
| `scale_q`, `scale_feasible`, `scale_localMin_iff`, `scale_strictLocalMin_iff` | PO-SCALE (b) | proved | for ANY linear automorphism `C` and row scalings `r_i > 0` (`H̃ = C*HC`, `c̃ = C*c`, `ã_i = r_iC*a_i`, `b̃_i = r_ib_i`; diagonal `C_s` is self-adjoint). Box bounds are rows of the `QProb` |
| `scale_pd_null_iff` | rule SCALE, `H̃ ≻ 0` on `null(Ã_W)` iff `H ≻ 0` on `null(A_W)` | proved | `r_i ≠ 0` |

### Group 13d (FROB-TRACK-FP) — proved (statement reviewed @ `9b02b23b6`)

T-LU r5 §3.3 Theorem FROB-TRACK-FP, the 7-step procedure transcribed operation by operation
(`FrobTrackFp.lean`, `FT.step`; FAIL = `a_lo ≤ 0`, the model has no NaN/`+∞`).

| Lean name | Statement | Verdict | Notes |
|---|---|---|---|
| `ft_T2_wrong_sign` | the proof step "`(1 + ‖α₋‖²)‖z‖²/α_j² ≤ T₂` (denominator down, all positive)" | **FALSE in every model when `a_lo²` underflows** | `fl(a_lo·a_lo) = 0` ⇒ `a_lo ×dn a_lo = pred(0) = −η` ⇒ `T₂ < 0` (numerator `≥ η`); binary64: any `0 < a_lo < 2⁻⁵³⁷·⁵`; the `c_hi` defect's mechanism (`chi_term_wrong_sign`) |
| `ft_counterexample` | Theorem FROB-TRACK-FP: "if the step does not FAIL then `Φ′_hi ≥ ‖B′⁻¹‖_F²`" | **REFUTED** | complete run in the inhabitant `trivialModel`: `m = 1`, `B = [1]`, `a = [3η]`, exact `α̂, ẑ, û`, `Φ_hi = 1`, residual bounds `0` (all valid); `a_lo = η`, `a_lo ×dn a_lo = η² − η < 0`; the step does not FAIL and returns `Φ′_hi < 0 < ‖B′⁻¹‖_F²`. A binary64 run with the design's computed `ρ` (floors `≈ 2⁻⁵³⁷`) also exists on paper: `B = [2³⁰]`, `a = [2⁻⁵¹⁰]` (`α_j = 2⁻⁵⁴⁰`, `e_α ≈ 2⁻⁵⁶⁷`, `a_lo² ≈ 2⁻¹⁰⁸⁰` underflows, `T₂ ≈ −2¹⁰¹⁴` finite) — not formalized |

Fix (as for `c_hi` at `61aad73a5`): `T₂ := (((1 +up A_hi) ×up (ζ_hi ×up ζ_hi)) /up a_lo) /up a_lo`, or
FAIL when `a_lo ×dn a_lo ≤ 0`. The soundness of a corrected step is NOT proved here (open).
*(2026-12-14: now proved for the adopted corrected step — group 14b, `stepFix_sound`.)*

### Group 14a (Corollary COL, exact) — proved (statement reviewed @ `79475b9bb`)

| Lean name | Design | Verdict | Notes / added hypotheses |
|---|---|---|---|
| `corollary_col` | T-LU r4/r5 §3.1 Corollary COL (`σ_min(B) ≤ (1 + ‖r_j‖)/‖ẑ_j‖`) | proved | for ANY `ẑ ≠ 0`, any `j`, `r = Bᵀẑ − e_j` with nothing assumed of `r` ("any accuracy"); stated for every lower bound `σ` on the singular values (`σ_min` included); `B` is NOT assumed nonsingular (`σ > 0` forces it; for `σ ≤ 0` the bound holds trivially) |

### Group 14b (the corrected FROB-TRACK-FP step) — proved (statement reviewed @ `79475b9bb`)

The corrected step (decided 2026-12-14): `T₂ := (N₂ /up a_lo) /up a_lo` — sequential
up-rounded division by the positive lower bound `a_lo`, never by the down-rounded
`a_lo ×dn a_lo` — and FAIL when `a_lo ≤ 0` or any reported upper bound (`Φ_hi`, `ρ_α`, `ρ_z`,
`ρ_u`) is non-finite or `≤ 0`. `FrobTrackFpFix.lean`.

| Lean name | Statement | Verdict | Notes / added hypotheses |
|---|---|---|---|
| `FT.T2fix`, `FT.stepFix` | the corrected `T₂` and FAIL set | definition | the decision's "non-finite" refusals have no counterpart in the no-overflow model; they only narrow the defined cases, so omitting them cannot make a proved defined case unsound |
| `stepFix_sound` | FROB-TRACK-FP (T-LU r5 §3.3) with the corrected `T₂`/FAIL set | proved | hypotheses: `B` nonsingular with `‖B⁻¹‖_F² ≤ Φ_hi`; true residual bounds `ρ_α ≥ ‖Bα̂ − a‖`, `ρ_z ≥ ‖Bᵀẑ − e_j‖`, `ρ_u ≥ ‖Bû − ẑ‖`; entries of `α̂, ẑ, û` finite doubles; `m ≤ 2²⁶`; no-overflow execution (as all of groups 9–13). Conclusions: `B′` nonsingular and `Φ′_hi ≥ ‖B′⁻¹‖_F²` |
| `dropj_dot`, `vn_dropj_le`, `abs_apply_le_vn`, `filterNe_length`, `filterNe_map_sum` | helpers (erased sums as Euclidean-norm facts; list↔Finset bridges) | proved | — |

The binary64 instance of the group 13d refutation (`B = [2³⁰]`, `a = [2⁻⁵¹⁰]`) is NOT formalized:
it needs a model inhabitant with genuine binary64 underflow (`fl(2⁻¹⁰⁸⁰) = 0`), which the abstract
model deliberately leaves unpinned; `ft_T2_wrong_sign` already states the mechanism for every model
with `fl(a_lo²) = 0`.

### Group 14c (rung r1's corrected FP conversion) — proved (statement reviewed @ `79475b9bb`)

The corrected conversion (decided 2026-12-14): `σ_lo^{r1}` is DEFINED only if finite and
`> 0` (else the rung FAILs to UNRESOLVED, liveness only), and `Φ_hi := (m /up σ) /up σ` —
sequential up-rounded division by the positive lower bound, never `m /up σ²` — refused if
non-finite or `≤ 0`. Only the conversion is formalized; the exact part of PO-L1 stays open by
decision. `R1Fp.lean`.

| Lean name | Statement | Verdict | Notes / added hypotheses |
|---|---|---|---|
| `isUnit_of_sigma_pos` | a positive lower bound on the singular values forces `B` nonsingular | proved | — |
| `FPModel.r1Convert` | the corrected conversion with its `σ ≤ 0` and `Φ_hi ≤ 0` refusals | definition | the decision's non-finiteness refusals are outside the no-overflow model; they only narrow the defined cases |
| `r1Convert_sound` | a non-refused `Φ_hi` satisfies `‖B⁻¹‖_F² ≤ Φ_hi` and certifies `B` nonsingular | proved | hypothesis: `σ` is a true lower bound on the singular values of `B` (`∀ v, σ‖v‖ ≤ ‖Bv‖`); positivity comes from the conversion's own guard; no-overflow execution. Route: `σ²‖B⁻¹‖_F² ≤ m` (`sq_mul_frobSq_inv_le`), then Claim OUT twice |

### Group 14d (PO-1(b) with the adopted concrete halving) — proved (statement reviewed @ `79475b9bb`)

Decided 2026-12-14: the final halving of APP-FP's lower bound is the concrete
`h := 0.5 ×dn ((λ_lo +dn κ_lo) −dn sqrt_up(sq))` — general transcription rule (iv): every halving
of a bound carries an explicit rounding direction. An unrounded `½·` on a lower bound is itself a
defect (a bracket of `3η` halves to `2η > 1.5η` under round-to-nearest); the down-rounded multiply
satisfies `h ≤ bracket/2` by Claim OUT alone, discharging `app_fp_bound`'s added hypothesis.
`PoR5.lean` (section `PO1b`).

| Lean name | Statement | Verdict | Notes / added hypotheses |
|---|---|---|---|
| `appHalfDn`, `appHalfDn_le` | the adopted halving and `appHalfDn ≤ bracket/2` | proved | by `mulDn_le` (Claim OUT); no binary64-specific halving-exactness is needed or used |
| `app_fp_bound_half` | `app_fp_bound` with `h := appHalfDn` and NO halving hypothesis | proved | remaining hypotheses exactly `app_fp_bound`'s: `λ_lo ≤ λ`, `κ_lo ≤ κ`, `c_hi ≥ ‖c‖`, `δ ≥ \|λ_lo − κ_lo\|`, `sq ≥ δ² + 4c_hi²` |
| `app_fp_half` | the transition bound `h(‖y‖² + β²) ≤ yᵀM_Ry + 2βyᵀc + β²κ` with `h := appHalfDn` | proved | same, plus APP's `λ‖y‖² ≤ yᵀM_Ry` |

### Group 14e (BAND-FP parts (i) and (ii)) — proved (statement reviewed @ `79475b9bb`)

T-LU r5 §3.2/§3.4: rF returns `ρ_hi ≥ ‖X̂B − I‖_F`, `ξ_hi ≥ ‖X̂‖_F`, per row `‖ẑ_j‖_lo`,
`(1 + ‖r_j‖)_hi`; `σ_lo := (1 −dn ρ_hi) /dn ξ_hi`, `σ_up := min_j (1 + ‖r_j‖)_hi /up ‖ẑ_j‖_lo`
over rows with `‖ẑ_j‖_lo > 0`; `K := σ_up /up σ_lo`. "σ is a valid lower bound on the singular
values" is encoded as `∀ v, σ‖v‖ ≤ ‖Bv‖` throughout, and "σ_up is a valid upper bound on σ_min" as
"every valid lower bound is `≤ σ_up`". NOT formalized: part (iii) (the a-priori size of `K`);
SLACK-RED, which the design combines with `σ_lo` (the `σ_lo` proved is the uncombined nucleus
reading); the design's non-finiteness refusals (no-overflow model) — except the `ξ_hi > 0` divisor
test, which is a hypothesis per the general transcription rule. `BandFp.lean`.

| Lean name | Statement | Verdict | Notes / added hypotheses |
|---|---|---|---|
| `eq_zero_of_frob_eq_zero`, `frob_pos_of_inv_residual` | `‖M‖_F = 0 → M = 0`; residual `< 1` forces `‖X̂‖_F > 0` | proved | helpers |
| `band_sigma_lo_sound` | part (i) lower: `B` nonsingular and `σ_lo ≤ σ_min(B)` | proved | hypotheses: `ρ_hi ≥ ‖X̂B − I‖_F`, `ρ_hi < 1`, `ξ_hi ≥ ‖X̂‖_F`, `ξ_hi > 0` (the adopted divisor test); no sign assumption on `σ_lo` — a negative `σ_lo` is trivially valid |
| `band_sigma_up_sound`, `band_sigma_up_min` | part (i) upper: each row bound, and their min over any nonempty admissible row set, upper-bounds every valid lower bound | proved | per row: `0 < ‖ẑ_j‖_lo ≤ ‖ẑ_j‖`, `(1 + ‖r_j‖)_hi ≥ 1 + ‖Bᵀẑ_j − e_j‖`; via `corollary_col` + Claim OUT |
| `band_window` | part (ii): BAND (`σ_lo < τ ≤ σ_up`) ⇒ `τ/K ≤ σ_min(B)` and `σ_min(B) < K·τ` | proved | ADDED HYPOTHESIS `0 < σ_lo` (not in the design; necessary — see below), plus `0 < τ`, `σ_lo` valid lower bound, `σ_up` valid upper bound; stated for any `τ`, the design's `τ_B` included |
| `band_untied_refuted` | part (ii) WITHOUT `σ_lo > 0` is FALSE | **refuted** | valid untied readings in `trivialModel`: `B = [η]`, `X̂ = [η⁻¹]`, `ρ_hi = 0`, `ξ_hi = η⁻¹`, `‖ẑ‖_lo = 1`, `(1+‖r‖)_hi = 1`, `τ = τ_B = 1.85e−11`; verdict BAND, part (i) intact, but `σ_lo = −η²` (the quotient `η(1−η)` rounds down a whole `η`), `K < 0`, and `σ_min < K·τ_B` fails (`0` is a valid lower bound, `K·τ_B < 0`). The design proof's "`σ_lo ≥ σ_up/K` by Claim OUT" assumes the sign. Same `pred`-of-underflowing-quotient family as group 13d |

*Classification caveat (2026-12-14, the `79475b9bb` review):* `band_untied_refuted` is an
ABSTRACT-MODEL counterexample (`trivialModel`), NOT a reachable binary64 BAND instance — no
binary64 run is exhibited or claimed; the `σ_lo > 0` guard stays required regardless. By contrast
the unclamped `α_s` refutation (group 15d) HAS a genuine binary64 counterexample (any positive
quotient `< η/2` rounds to `0` and `pred`s to `−η`) and remains stated as such.

### Group 14f (PO-WEYL-FP) — proved (statement reviewed @ `79475b9bb`; `weylAt` and `weylAt_sound` REVIEWED 2026-12-22, independent statement review @ `c6865400d`; `diff_norm` @ `3e761b6eb`)

The adopted transcription of WEYL-S (2026-12-14): `s := ρ_s ×dn γ_s` required finite `> 0`;
`Φ̃_hi := (Φ_old /up s) /up s` (sequential, never `Φ_old /up s²`); `t := sqrt_up(Φ̃_hi) ×up ε`
required `< 1`; `d := 1 −dn t` required `> 0`; `bound := (Φ̃_hi /up d) /up d`, refused if
non-finite or `≤ 0`. `WeylFp.lean`, against the exact `weyl_s` (group 13b-adjacent, RankRepair).

| Lean name | Statement | Verdict | Notes / added hypotheses |
|---|---|---|---|
| `FPModel.weylBound` | the executable bound with its four refusals | definition | the non-finiteness refusals are outside the no-overflow model; they only narrow the defined cases |
| `weylBound_sound` | a non-refused `bound` certifies `B_new` nonsingular and `‖B_new⁻¹‖_F² ≤ bound` | proved | hypotheses: exactly `weyl_s`'s data hypotheses (old basis nonsingular, `Φ_old ≥ ‖B_old⁻¹‖_F²`, positive diagonals, `ρ_s ≤ min R_new/R_old`, `γ_s ≤ min C_new/C_old`, `ε ≥ ‖E‖₂`) plus `ε ≥ 0`; the exact premise `√Φ̃·ε < 1` is NOT assumed — the FP guard `t < 1` implies it; no-overflow execution |
| `FPModel.weylAt` | the same bound with the scale factor `s` as an argument, with the same four refusals | definition | [ADDED 2026-12-22] `weylBound` is now defined as the instance `s := ρ_s ×dn γ_s`; it unfolds to its former text |
| `weylAt_sound` | a non-refused `weylAt` certifies `B_new` nonsingular and `‖B_new⁻¹‖_F² ≤ bound`, for every `s ≤ ρ_s·γ_s` | proved | [ADDED 2026-12-22] the hypotheses of `weylBound_sound` and `s ≤ ρ_s·γ_s`; `0 < s` follows from the first refusal; the exact product `s = ρ_s·γ_s` is allowed, which `weylBound_sound` does not cover; `weylBound_sound` keeps its name and statement and is now a corollary; no-overflow execution |
| `FPModel.diff_norm` | the `ε` of a program: for a list of the places where `T` and `S` differ, each once and at most `2²⁶`, `nrm2_hi` of the differences, each stepped up, bounds `‖T − S‖₂` | proved | [ADDED 2026-12-22] the entries of `T` and `S` are exact numbers: a scaled entry that was rounded is not covered, nor an entry stored in several parts |

### Group 14g (PO-L2a, the streamed `σ_lo` — final conversion only) — proved (statement reviewed @ `79475b9bb`)

rF streams the squares: `ρ_acc ≥ ‖X̂B − I‖_F²`, `ξ_acc ≥ ‖X̂‖_F²` accumulated upward, then
`σ_lo := (1 −dn sqrt_up(ρ_acc)) /dn sqrt_up(ξ_acc)` under the adopted guards (2026-12-14):
`ξ_acc > 0` and numerator `> 0`, else no reading (liveness only). `BandFp.lean`
(`FPModel.streamSigmaLo`).

*Classification caveat (2026-12-14, the `79475b9bb` review):* this is the FINAL CONVERSION ONLY —
`streamSigmaLo_sound` takes already-valid streamed accumulators as hypotheses; it does NOT prove
the streaming invariant that maintains `ρ_acc` and `ξ_acc` row by row (PO-L2a's loop invariant).
PO-L2a remains a conditional component here. *(Later on 2026-12-14: the streaming invariant and
the one-theorem composition are group 16a below, `po_l2a_sound`, and the errata-G16-guarded
executable form is group 16c, `po_l2a_guarded_sound` — conditional schemas, reviewed 2026-12-14; this caveat
stands as the review wrote it.)*

| Lean name | Statement | Verdict | Notes / added hypotheses |
|---|---|---|---|
| `streamSigmaLo_sound` | a non-refused streamed `σ_lo` certifies `B` nonsingular and `σ_lo ≤ σ_min(B)` — FINAL CONVERSION ONLY, given already-valid accumulators | proved | hypotheses: the two accumulated-square bounds (the streaming invariant that produces them is NOT proved here); `ρ_acc < 1` is NOT assumed — the numerator guard forces `√ρ_acc < 1`; through Theorem INV at `ρ := √ρ_acc`; no-overflow execution |

### Group 14h (COP-FP test S, T-CC r4 §3) — proved (statement reviewed @ `79475b9bb`)

Test S clears a set `J` (`Ψ_JJ` nonsingular and `y := Ψ_JJ⁻¹1` has a component `≥ 0`) from ANY
`X̂`, `ŷ`, with `δ_hi := ‖X̂(1 − Ψ_JJŷ)‖_∞ /↑ (1 −↓ ρ_hi)` and the adopted divisor guard
`1 −dn ρ_hi > 0` (2026-12-14). The ∞-norms are encoded componentwise, as the design computes them
(absolute row sums `≤ ρ_hi`; `|w_i| ≤ r`). `CopFp.lean`.

| Lean name | Statement | Verdict | Notes / added hypotheses |
|---|---|---|---|
| `linf`, `le_linf`, `linf_attained`, `linf_mulVec_le` | the componentwise sup and its row-sum operator bound | proved | helpers (bare-hands `Finset.sup'`) |
| `isUnit_of_linf_residual` | absolute row sums of `X̂A − I` all `≤ ρ < 1` force `A` nonsingular | proved | ∞-norm Neumann injectivity |
| `cop_sign_enclosure` | `y_i ≥ ŷ_i −dn (r /up (1 −dn ρ_hi))` for every `i`, with `A` nonsingular | proved | hypotheses: the two componentwise reading bounds and the adopted guard `1 −dn ρ_hi > 0`; `ρ_hi < 1` is NOT assumed — the guard implies it; no accuracy of `X̂`, `ŷ` assumed; no-overflow execution |
| `cop_test_s_clears` | the verdict: computed `ŷ_i −dn δ_hi ≥ 0` clears the set (`(Ψ_JJ⁻¹1)_i ≥ 0`, `Ψ_JJ` nonsingular) | proved | immediate corollary |

### Group 14i (B-FP, rev8 §5.2) — proved (statement reviewed @ `79475b9bb`)

The shipped `pivot_body` (`rank_certificate.cpp` at `61aad73a5`, lines 379–416):
`piv_lo := max(0, |π̂| −dn E_dot(n, ν_a ×up ν_p))`;
`H_hi := nrm2_hi(ĥ) +up (Γ(n) ×up α_F ×up ν_p) +up ((nη) ×up sqrt_up(m))`;
`c_hi_B := ν_a /up σ_lo`; `d_lo_B := (piv_lo −dn (c_hi_B ×up H_hi)) /dn ν_p`. On the `ν_p`
divisor (a code question answered 2026-12-14): `p = 0` DOES reach the division at
`rank_certificate.cpp:411`, but `ν_p = nrm2_hi(p) > 0` by construction (`fp_outward.cpp:140`),
and with `p = 0` the numerator is negative, so `d_lo_B` is trivially valid — the Lean theorem
takes `ν_p > 0` as a hypothesis and assumes nothing else about `p`. `BLemmaFp.lean`.

| Lean name | Statement | Verdict | Notes / added hypotheses |
|---|---|---|---|
| `vn_le_of_orth` | Pythagoras: adding an orthogonal vector cannot shorten | proved | helper |
| `FPModel.pivLo`, `hHiB`, `cHiB`, `dLoB` | the four computed quantities, transcribed from `RC.cpp:404-411` | definition | `H_hi` keeps the shipped `(nη)√m` term (group 13a proved it removable; the shipped formula is the one modelled) |
| `dLoB_sound` | `d_lo_B ≤ ‖a − Ac‖` for EVERY `c` (Lemma B's executable form) | proved | hypotheses: `a, p` finite doubles; `n, m ≤ 2²⁶`; `0 < σ` with `σ ≤ σ_min(A)` (`∀ v, σ‖v‖ ≤ ‖Av‖`); `α_F ≥ ‖A‖_F`; the adopted `ν_p > 0`; a least-squares solution `c*` with `Aᵀ(a − Ac*) = 0` (the same supplied-normal-equation hypothesis as `certify_rank_sound`). Route: BK-DOT (`dotFl_err` + `eDot`) for `piv_lo ≤ |aᵀp|`; group 13a's `H_hi` bound; Lemma B's argument at `σ` with `‖c*‖ ≤ ‖a‖/σ` by Pythagoras; a positive FP numerator forces `|aᵀp| > 0` hence `p ≠ 0`, and a nonpositive one is trivially below any distance |

### Group 14j (SLACK-RED, exact) — proved (statement reviewed @ `79475b9bb`)

T-LU r5 §3.1's SLACK-RED, the exact bound behind §3.6's nucleus conversion (previously PAPER, "Not
formalized" in the group 7 list): for the slack-reduced basis `B = [[B₁₁, 0], [B₂₁, I]]`,
`‖B⁻¹‖_F² ≤ (1 + ‖B₂₁‖₂²)‖B₁₁⁻¹‖_F² + (m − m_s)`. `RankRepair.lean` (section `SlackRed`).

| Lean name | Statement | Verdict | Notes / added hypotheses |
|---|---|---|---|
| `frobSq_fromBlocks`, `frobSq_one`, `frobSq_neg`, `frobSq_mul_le` | block Frobenius decomposition; `‖I‖_F² = card`; `‖NM‖_F² ≤ ν²‖M‖_F²` for an operator-2 bound `ν` on `N` | proved | helpers |
| `slack_red` | `B` nonsingular and `‖B⁻¹‖_F² ≤ (1 + ν²)‖B₁₁⁻¹‖_F² + (m − m_s)` | proved | hypotheses: `B₁₁` nonsingular, `0 ≤ ν`, `ν ≥ ‖B₂₁‖₂` encoded as `∀ v, ‖B₂₁v‖ ≤ ν‖v‖`; the slack block is `I` (the same bound for a diagonal block with entries `±1` is `slack_red_signed`, for `−I` `slack_red_neg`, and `slack_red_needs_unit` shows that entries that are only nonzero are not enough; all three in `LuCert.lean`). Route: explicit block inverse `[[B₁₁⁻¹, 0], [−B₂₁B₁₁⁻¹, I]]` |

### Group 14k (CONG-FP, PO-1(a) — conditional component) — proved (statement reviewed @ `79475b9bb`)

The executable mode-A swap curvature bound against the exact `swap_lambda` (MS78 (22)). Per the
binding general transcription rule (i), the design text's division by the up-rounded square `(·)²up` is
transcribed as SEQUENTIAL down-rounded division: `D := 1 +up (‖ŷ + e_q‖_hi +up e_y)`,
`λ′_lo := (λ_lo /dn D) /dn D`. `CongFp.lean`.

*Classification caveat (2026-12-14, the `79475b9bb` review):* a CONDITIONAL COMPONENT — the scalar
propagation is sound (`cong_err`, `congLam_le`, `cong_fp_sound`), but the executable obligation is
conditional on the TOTAL error bound `e_y` (taken as a hypothesis, not constructed here) and on
the externally enforced `λ_lo ≥ 0` guard. *(Later on 2026-12-14: `e_y` is constructed in group
16b below, `cong_fp_constructed` — reviewed 2026-12-14; this caveat stands as the review wrote it, and the
`λ_lo ≥ 0` guard remains externally enforced there too.)*

| Lean name | Statement | Verdict | Notes / added hypotheses |
|---|---|---|---|
| `cong_err` | the `ν_S·β·ρ_π` propagation piece of `e_y`: `‖Sᵀπ_p − Sᵀπ̂_p‖ ≤ ν_S·β·ρ_π` | proved | `ν_S ≥ ‖Sᵀ‖₂`, `β ≥ ‖B⁻ᵀ‖₂` (operator encodings), `ρ_π ≥ ‖Bᵀπ̂_p − e_p‖`, `ν_S, β ≥ 0`, `B` nonsingular |
| `FPModel.congLam` | the adopted `D` and `λ′_lo` | definition | sequential division per rule (i) |
| `congLam_le` | `λ′_lo ≤ λ/(1 + ‖y + e_q‖)²` | proved | hypotheses: `λ_lo ≤ λ`, TOTAL error `‖y − ŷ‖ ≤ e_y` (its `E_dot` component is the `dotFl_err`/`eDot` pattern of groups 9/14b/14i, not repeated), `‖ŷ + e_q‖ ≤ z_hi`; ADDED HYPOTHESIS `0 ≤ λ_lo` — the exact core needs `0 ≤ λ`, and a negative `λ_lo` divided by a larger denominator moves the WRONG way, so a `λ_lo < 0` reading must be refused, not converted |
| `cong_fp_sound` | `λ′_lo` is a valid curvature bound for the swapped `GᵀM_sG`, `G = msG y q` | proved | the above plus `swap_lambda`'s `y_q ≠ 0` and `λ` valid for `M_s` |

### Group 14l (PO-6, mode B's DenseBorder) — proved (statement reviewed @ `79475b9bb`)

The block-elimination half of PO-6. The other half — that Theorem MB's residuals are evaluated on
the ORIGINAL rows, so no property of the Schur complement is needed for soundness — is how MB is
already stated (`mb_gradient` and the `MBData` theorems take ANY computed pair and only its
explicit residuals); no new statement is needed for it. `ModeB.lean` (section `PO6`).

| Lean name | Statement | Verdict | Notes / added hypotheses |
|---|---|---|---|
| `po6_block_elim` | with `K₀` and `C = V − UᵀK₀⁻¹U` nonsingular, `z := C⁻¹(c − UᵀK₀⁻¹b)`, `x := K₀⁻¹(b − Uz)` solve `K₀x + Uz = b`, `Uᵀx + Vz = c`, and `[[K₀, U], [Uᵀ, V]]` is nonsingular | proved | exact statement; the computed solve's floating-point error needs no bound here precisely because of MB's original-rows evaluation |

### Group 15a (AXPY, Claim AX) — proved (statement reviewed @ `79475b9bb`)

*(2026-12-14; code pin added 2026-12-21)* The descent certificate in floating point, group 15:
formalized against the APPROVED TRANSCRIPTION of the dense design §5.5 (errata G5/G6 applied; decided
2026-12-14); each definition transcribes the approved formula. The code is
`src/qp/kernel/descent_certificate.cpp` @ `8eb564cb5`, compared with the transcription by reading.
`DescentFp.lean`. Same no-overflow scope as groups 9–14, over the extended model `FPModelR`
(groups 9–14's `FPModel` plus the two result-relative laws below), except the value-level theorems of
group 15c, which cover overflow in the descent test. The design's other non-finiteness refusals have
no counterpart here and only narrow the defined cases.

**Model extension (15a; isolated in `FPModelR` on 2026-12-14):** two result-relative rounding
laws — `fl_err_res` (`|fl(x) − x| ≤ u·|fl(x)| + η/2`) and `fl_add_err_res`
(`|fl(a+b) − (a+b)| ≤ u·|fl(a+b)|` for doubles `a`, `b`) — round-to-nearest's
half-ulp-of-the-RESULT law. The addition form is "addition is exact when subnormal" (the
second check item) in exactly the form Claim AX's proof needs: a double sum carries NO absolute
error term relative to its rounded value (a sum that rounds subnormal is exact; a normal result
errs by ≤ half its ulp). Scope, in the approved wording (verbatim): both laws are
true of binary64 round-to-nearest-even with gradual underflow; FALSE under flush-to-zero / denormals-are-zero.
NEITHER is derivable from `fl_err`/`fl_add_err` — relative-to-exact leaves a second-order
`u²(|s_j| + |t_j|)/(1 − u)` deficit that the formula's `η` cannot absorb, so without the new laws
Claim AX as written is not provable.

Platform assumptions under which the two laws, and so every group-15 theorem over `FPModelR`, describe
a real execution (also in the `FPModelR` docstring): round-to-nearest-even with flush-to-zero and
denormals-are-zero cleared (`FpEnvGuard`; the guard's AArch64 half was compiled on one arm64 Mac, and
one flush-to-zero and rounding check passed there); no x87 extended-precision evaluation; no FMA
contraction and no reassociation — a requirement on the descent module; no overflow (no theorem over
`FPModelR` takes a no-overflow argument).

*Note (2026-12-14, field isolation at `5303d13ea`; REVIEWED 2026-12-18 by the groups 5–10
re-scoped review @ `ff233ad5b` — the `79475b9bb` review predates it and could not see it; its first
blocking correction, that the two laws added as fields of `FPModel` narrowed every earlier theorem,
is what the isolation answers):* the result-relative laws live in
`structure FPModelR extends FPModel` (`DescentFp.lean`), NOT as fields of `FPModel`: every
groups 9–14 theorem is stated over `FPModel` exactly as at `0834a1a3a` (the pre-group-15 state) —
diff-verifiable: as of `5303d13ea` every groups 9–14 `.lean` file, `FpModel.lean` included, was
byte-identical to its `0834a1a3a` state (later commits edit only comments and docstrings in some of
them) — so no groups 9–14 theorem changed statement, model class, or proof
dependency through the new laws. Group 15's theorems quantify over `FPModelR`. Non-vacuity:
`trivialModelR extends trivialModel` satisfies both laws with error `0` (the groups 9–14 witness
proofs are reused unchanged through `toFPModel := trivialModel`).

| Lean name | Statement | Verdict | Notes / added hypotheses |
|---|---|---|---|
| `axpyC_ge` | `c_j` bounds `\|x⁺_j − s_j\|`, the SNAP case included | proved — the first review check item resolved | holds for EVERY real `x⁺_j`; nothing is assumed of the snap value `b` (Claim OUT + `pred(v) = −succ(−v)`, `fl(−x) = −fl(x)`) |
| `axpy_coord_sound` | **Claim AX**, per coordinate: `\|x⁺_j − (x_j + α·d_j)\| ≤ δ_hi,j` with `t_j = fl(α·d_j)`, `s_j = fl(x_j + t_j)`, `δ_hi,j = (u ×up (\|s_j\| +up \|t_j\|)) +up η +up c_j` | proved | hypothesis: `x_j` a stored double; `x⁺_j` ARBITRARY (snap, clamp, or `s_j` itself — all covered through `c_j`); the proof consumes `u(\|s\|+\|t\|) + η/2 + c`, so `+up η` carries a factor-2 slack GIVEN subnormal-exact addition, and is consumed exactly if the addition is only given the half-ulp-of-result law |
| `axpy_copied` | a copied coordinate (`d_j = 0`, no snap) deviates by `0 = δ_hi,j` | proved | — |

### Group 15b (the line-model bounds) — proved (statement reviewed @ `79475b9bb`)

*(2026-12-14)* Design §5.5's `ε_g`, `ε_h`, `γ_hi`, `κ_hi`, `κ_lo`, approved transcription. A row of
`H` is a LIST of (entry, operand) pairs, so `r_j` is the stored-entry count as the design says (for
a dense row the list is `ofFn` and the sum is the matrix-vector entry). `dot_hi(|a|, |b|)` is
formalized concretely as the up-accumulated `s = add_up(s, mul_up(|a_k|, |b_k|))` (`dotHi`,
`dotHiV`); every theorem that READS a `dot_hi` value takes it as an arbitrary real with the stated
lower bound, which `dotHi_ge`/`dotHiV_ge`/`dotHiV_ge_mul_abs` discharge for the concrete one.
`DescentFp.lean`.

| Lean name | Statement | Verdict | Notes / added hypotheses |
|---|---|---|---|
| `sumUp_ge`, `dotHi_ge`, `dotHiV_ge`, `dotHiV_ge_mul_abs`, `eDot_nonneg`, `dotFl_err_eDot` | `Σup`, `dot_hi` and `E_dot` plumbing | proved | `dotFl_err_eDot`: a plain `K ≤ 2²⁶`-term dot errs by `≤ E_dot(K, P)` for any `P ≥ Σ\|a_k b_k\|` (BK-DOT packaged: `dotFl_err_θ` + `eDot_ge`) |
| `rowGHat_err` | `ε_g,j := (Γ(r_j+1) ×up (\|g_j\| +up a_j)) +up r_j·η` bounds the loop `s = g_j; s += fl(h·x)` | proved — the `r_j·η` review check item resolved | `r_j·η` IS enough for the `r_j + 1` summands: `g_j` enters exactly and additions carry no absolute error (`fl_add_err`), so the absolute floor is the `r_j` products' `(1+θ)·r_j·η/2 ≤ r_j·η`; and `r_j·η` needs NO rounding — it is exact for `r_j < 2⁵³` (`fl_nat_eta`). `Γ(r_j+1)` (not `Γ(r_j)`) is required: the first product passes through `r_j + 1` roundings. Hypotheses: `g_j` a stored double, `r_j + 1 ≤ 2²⁶`, `a_j ≥ Σ\|h_k x_k\|` |
| `rowHHat_err` | `ε_h,j := (Γ(r_j) ×up a_j) +up r_j·η` bounds the loop `s = 0; s += fl(h·d)` | proved | `Γ(r_j)` suffices here (exact first addition into `0.0`); `r_j ≤ 2²⁶` |
| `gammaHi_sound` | `γ ≤ γ_hi := γ̂ +up E_dot(n, P_γ) +up dot_hi(ε_g, \|d\|)` | proved | `γ` = the true `∇q(x)ᵀd` at the stored `x`; hypotheses: `n ≤ 2²⁶`, per-coordinate `\|ĝ_k − ∇q(x)_k\| ≤ ε_g,k` (from `rowGHat_err`), `P_γ ≥ Σ\|ĝ_k d_k\|`, `D_g ≥ Σ ε_g,k·\|d_k\|` |
| `kappaHi_sound`, `kappaLo_sound` | `κ_lo ≤ κ ≤ κ_hi` with `κ_hi := κ̂ +up E_dot(n, P_κ) +up dot_hi(\|d\|, ε_h)`, `κ_lo := (κ̂ −dn E_dot(n, P_κ)) −dn dot_hi(\|d\|, ε_h)` | proved | `κ` = the true `dᵀHd`; same shape of hypotheses with `ε_h` from `rowHHat_err` |
| `gammaHiF_ge_dotFl`, `kappaLoF_le_dotFl` | `γ̂ ≤ γ_hi` and `κ_lo ≤ κ̂` (the error terms are non-negative) | proved | what branch (b)'s orientation `γ_hi < 0 ⇒ γ̂ < 0` and the step rule's `κ_lo > 0 ⇒ κ̂ > 0` rest on (used by group 15d) |

### Group 15c (CERT and Theorem D-FP) — proved (statement reviewed @ `79475b9bb`; the value-level theorems REVIEWED 2026-12-21, independent statement review @ `68a7aa137`)

*(2026-12-14)* Design §5.5, errata G5 applied. `T_hi(α)` transcribed verbatim: left-associated
`+up` chain of `α ×up γ_hi`, `Q := 0.5 ×up P`, `Σup_j (BIG_j ×up δ_hi,j)` and
`(0.5 ×up h_max) ×up S ×up S` with `S := Σup_j δ_hi,j`. In the no-overflow model every quantity is
finite, so `CERT` there is `0 < α` plus `T_hi(α) < 0`. `DescentFp.lean`.

*(2026-12-21)* **The test with overflow.** `succ(−∞) = −DBL_MAX` and `pred(+∞) = DBL_MAX`, so an
overflowed operation can return a finite bound. Theorem D-FP is therefore also stated for operations
on binary64 VALUES (finite, `±∞`, NaN), from three facts, each for finite operands and a finite
result: `a + b ≤ add_up(a, b)`, `a·b ≤ mul_up(a, b)`, `mul_dn(a, b) ≤ a·b`. The no-overflow theorem
is a corollary. A finite `T_hi` implies that every value the test computes is finite, so the code's
`isfinite(t_hi)` is the only finiteness test needed on those values; the other hypotheses stay. The
code can certify a step after a concealed overflow, and the descent is still true.

**The `α ×dn α` decision (the shape flagged at review): SOUND as written, no guard needed — proved,
`certP_ge`.** When `α²` underflows, `α ×dn α = pred(0) = −η < 0`; still `α ×dn α ≤ α²` by Claim
OUT, and in the `κ_hi < 0` branch the rounded product MULTIPLIES `κ_hi`, so a lower bound of `α²`
times a negative `κ_hi` is an upper bound of `α²κ_hi` (indeed `(−η)·κ_hi > 0 > α²κ_hi`), and the
outer `×up` is sign-agnostic. The two refuted shapes (`ft_T2_wrong_sign`, `chi_term_wrong_sign`)
were DIVISIONS by the rounded product — there the sign flip moves the bound to the wrong side; a
multiplication cannot.

| Lean name | Statement | Verdict | Notes / added hypotheses |
|---|---|---|---|
| `certP_ge` | `α²κ ≤ P` for `κ ≤ κ_hi`, both branches of errata G5's `P`, underflowed `α ×dn α = −η` included | proved | needs no sign test on `α ×dn α` and no `α > 0` |
| `FPModelR.certified_descent_fp` | **Theorem D-FP** (modular, no overflow): `0 < α` and `T_hi(α) < 0` imply `q(x⁺) < q(x)` EXACTLY, for the stored `x`, `x⁺` and the QP's own `g`, `H` | proved | hypotheses are exactly groups 15a/15b's claims: `γ ≤ γ_hi`, `κ ≤ κ_hi`, per-coordinate `ε_g`/`ε_h` validity, per-coordinate `\|x⁺_j − (x_j + αd_j)\| ≤ δ_hi,j`, plus `\|H_ij\| ≤ h_max` and `0 ≤ h_max` (a max of absolute values). Proof is the sketch given at review: `lemmaD_identity` twice (`y = x + αd`, then `δ = x⁺ − y` at step 1), `\|∇q(y)_j\| ≤ \|ĝ_j\| + ε_g,j + α(\|ĥ_j\| + ε_h,j)`, `\|δᵀHδ\| ≤ h_max(Σ\|δ_j\|)²`. Statement unchanged; since 2026-12-21 a corollary of `OutwardOps.certified_descent_fp` (`valueOps`) |
| `OutwardOps.certThi_ge`, `OutwardOps.certified_descent_fp` | **Theorem D-FP on values, overflow not excluded**: `q(x⁺) − q(x) ≤ T_hi(α)`, and descent when `T_hi(α) < 0`, if every value of `CertFinite` is finite | proved; REVIEWED 2026-12-21 (independent statement review @ `68a7aa137`) | arithmetic: only the three facts of `OutwardOps`. The other hypotheses are those of `FPModelR.certified_descent_fp` |
| `OutwardOps.certFinite_of_total` | a finite `T_hi` implies every value of `CertFinite` | proved; REVIEWED 2026-12-21 (independent statement review @ `68a7aa137`) | `NonfiniteRules` (how the operations treat `±∞` and NaN), `0 < α`, `0 ≤ h_max`, `0 ≤ δ_hi,j` |
| `OutwardOps.certified_descent_of_total` | **the test the code makes**: `T_hi(α)` finite and `< 0` gives descent | proved; REVIEWED 2026-12-21 (independent statement review @ `68a7aa137`) | `NonfiniteRules` and the other hypotheses of the modular theorem; the test itself does not check that the bounds are true |
| `OutwardOps.finite_list_needed` | with the three facts alone, a finite `T_hi < 0` does not imply descent | proved (countermodel); REVIEWED 2026-12-21 (independent statement review @ `68a7aa137`) | operations that return a finite value from non-finite operands |
| `landedOps`, `landedOps_rules` | the code's `succ(a + b)`, `succ(a·b)`, `pred(a·b)` with a largest finite value `Ω` satisfy the three facts and `NonfiniteRules` | proved; REVIEWED 2026-12-21 (independent statement review @ `68a7aa137`) | `Ω` representable; no no-overflow premise. Rests on `FPModel`; IEEE overflow is the definition `rndX` |
| `landed_mulUp_conceals`, `landed_mulDn_conceals` | a product that overflowed to `−∞` (up) or `+∞` (down) is returned as `−Ω` or `Ω` | proved; REVIEWED 2026-12-21 (independent statement review @ `68a7aa137`) | — |
| `concealed_overflow` | a certified, true descent with `fl(α·γ_hi) = −∞` | proved (instance); REVIEWED 2026-12-21 (independent statement review @ `68a7aa137`) | EXACT ARITHMETIC with `Ω = 64`, not a binary64 execution; it also shows that the hypotheses of `certified_descent_of_total` can be met |
| `denseGHat_err`, `denseHHat_err` | the dense (`r_j = n`) `ε_g`/`ε_h` claims with computed `dot_hi` values | proved | composition of `rowGHat_err`/`rowHHat_err` with `dotHi_ge` |
| `dense_descent_fp` | **Theorem D-FP, end to end**: `T_hi(α) < 0` with EVERY input computed as designed (`ĝ`, `ε_g`, `ĥ`, `ε_h`, `γ_hi`, `κ_hi`, the `dot_hi` values, the AXPY `δ_hi`) gives exact descent of the stored step | proved | hypotheses: `x`, `g` stored doubles; `n + 1 ≤ 2²⁶`; `0 < α`; `h_max` bounds; `x⁺` arbitrary per coordinate (snap/clamp covered) |
| `dense_kappaLo_sound` | the dense `κ_lo ≤ dᵀHd` | proved | what the step rule's `κ_lo > 0` reads |

### Group 15d (the computed step-rule inputs) — proved (statement reviewed @ `79475b9bb`)

*(2026-12-14)* Design §5.5 "the one step rule", errata G6 applied; `DescentFp.lean`. The computed
forms are shown to satisfy `StepInputs.Admissible` (groups 1–4), so every `stepRule_*` property of
the ideal rule — non-negativity, zero-step kind, certification, and `stepRule_descent` — transfers
to the computed rule. The design's "non-finite ⇒ NoCertifiedStep" refusals are outside the
no-overflow model and only narrow the defined cases.

| Lean name | Statement | Verdict | Notes / added hypotheses |
|---|---|---|---|
| `alphaD_le` | `α_D := (2 ×dn (−γ_hi)) /dn κ_hi ≤ −2γ_hi/κ_hi` in branch (b) | proved | no guard needed: only the one-sided upper bound is used (a negative `α_D` only shrinks `newton`'s window) |
| `alphaSRaw_wrong_sign`, `alphaSRaw_neg_example` | **`α_s := (−γ_hi) /dn κ_hi` as written is REFUTED**: `0 ≤ α_s` fails | **refuted** | when the positive quotient `(−γ_hi)/κ_hi` rounds to `0` (binary64: any value `< η/2`, e.g. `γ_hi = −η`, `κ_hi = 2⁶⁰`), `α_s = pred(0) = −η < 0` — same `pred`-of-an-underflowing-positive family as groups 13d/14e; with it the rule can RETURN the moving step `α = −η < 0` (a soundness defect of the rule's properties, not liveness). `alphaSRaw_neg_example` is a complete `trivialModelR` witness with `γ_hi < 0 < κ_hi` |
| `alphaS_bounds` | the GUARDED `α_s := max(0, (−γ_hi) /dn κ_hi)` satisfies `0 ≤ α_s ≤ −γ_hi/κ_hi` | proved | the needed guard (equivalently: refuse `α_s < 0`); `α_N = 0` already maps to NoCertifiedStep inside `stepRule`, so the clamp degrades the underflowed case to a refusal |
| `alphaC_nonneg` | `α_c := fl(−γ̂/κ̂) ≥ 0` when `γ̂ ≤ 0` and `κ̂ > 0` | proved — the deliverable's `α_c` item | plain round-to-nearest, no `pred`; `κ_lo > 0 ⇒ κ̂ > 0` through `κ_lo ≤ κ̂` (`kappaLoF_le_dotFl`), and in branch (b) the orientation `γ̂ ≤ 0` comes from `γ̂ ≤ γ_hi < 0` (`gammaHiF_ge_dotFl`) |
| `tauC_ge` | branch (c)'s threshold `(2 ×up γ_hi) /up (−κ_hi) ≥ 2γ_hi/\|κ_hi\|` | proved | `\|κ_hi\| = −κ_hi` in branch (c) |
| `computedInputs`, `computedInputs_admissible` | the computed `StepInputs` are `Admissible` | proved | hypotheses: orientation `γ̂ ≤ 0`; `κ_lo ≤ κ̂` (a formula fact, `kappaLoF_le_dotFl`); ratio test returns `α_max ≥ 0` (the ratio test is outside this group) |
| `computed_stepRule_descent` | the ideal step-rule safety transfers: a moving `α > 0` from the computed rule gives `q(x + αd) < q(x)` under true `γ_hi`/`κ_hi` bounds | proved | descent of the STORED step is Theorem D-FP (group 15c), gated by `CERT` |

### Group 15: the η and Γ terms, classified (same vocabulary as group 13a)

*(2026-12-14; relabelled 2026-12-14 per the `79475b9bb` review)* NECESSARY TERM (only with a NAMED
formalized necessity witness) / USED BY THE PROOF (necessity not shown) / LOOSE COEFFICIENT /
REMOVABLE; "Lean" = settled by a theorem here, "argued" = a paper argument, not in Lean.

| Term | Verdict | Basis |
|---|---|---|
| AXPY `δ_hi`'s `u ×up (\|s\| +up \|t\|)` | USED BY THE PROOF (necessity not shown) | the two roundings' first-order relative error (Lean: the proof consumes it) |
| AXPY `δ_hi`'s `+up η` | USED BY THE PROOF (necessity not shown); coefficient LOOSE by ≤ 2 GIVEN subnormal-exact addition | Lean (`axpy_coord_sound` consumes `η/2` for the product via `fl_err_res` plus `0` for the addition via `fl_add_err_res`; with only the half-ulp-of-result law on both operations, `η/2 + η/2` consumes it exactly). No removability witness: the abstract model's `succ(0) = η` floor blocks the zero-coordinate witnesses, and settling binary64 removability would need a concrete-grid model instance — not attempted |
| AXPY `δ_hi`'s `+up c_j` | USED BY THE PROOF (necessity not shown) | clamp/snap displacement is not bounded by `u`, `η` (Lean: `axpyC_ge` is what covers it) |
| `ε_g`'s `Γ(r_j + 1)` | USED BY THE PROOF (necessity not shown) as `Γ(r_j + 1)` — the `Γ(r_j)`-insufficiency is a counting argument, not a formalized witness (the first product passes through `r_j + 1` roundings: `θ_{r_j+1} > γ_{r_j}` for small `r_j·u`); the single shared coefficient is mildly LOOSE on `\|g_j\|`'s share (`g_j` suffers only `r_j` roundings) | Lean consumes `θ_{r_j+1}`; the `Γ(r_j)`-insufficiency is argued (counting), not a Lean refutation since the formula as written is the sufficient one |
| `ε_g`'s `+up r_j·η` | USED BY THE PROOF (necessity not shown for THIS term: the `eDot_needs_eta` mechanism is argued to transfer, not formalized here); coefficient LOOSE by ≈ 2 (`(1+θ)·r_j·η/2` is the consumed amount) | Lean (`rowGHat_err`); `r_j·η` itself is EXACT (`fl_nat_eta`, `r_j < 2⁵³`): no rounding direction needed — the review check item |
| `ε_h`'s `Γ(r_j)`, `+up r_j·η` | as `ε_g`'s, with no `+1` (exact first addition into `0.0`) | Lean (`rowHHat_err`) |
| `E_dot(n, P_γ)`, `E_dot(n, P_κ)` (`Γ(n)·P +up n·η`) | the `n·η` part NECESSARY TERM (witness `eDot_needs_eta`); the `Γ(n)·P` part USED BY THE PROOF (necessity not shown) | Lean, group 9 (`eDot_ge`, `eDot_needs_eta`) |
| `γ_hi`/`κ_hi`/`κ_lo`'s `dot_hi(ε_g, \|d\|)`, `dot_hi(\|d\|, ε_h)` | USED BY THE PROOF (necessity not shown) | first-order propagation of the per-coordinate errors (Lean consumes them) |
| CERT `Q`'s two-branch `P` (`α ×up α` vs `α ×dn α` endpoint) | USED BY THE PROOF (necessity of the case split not shown); the `κ_hi < 0` branch is SOUND as written, `pred(0) = −η` included — no sign guard needed | Lean (`certP_ge`) |
| CERT's `Σup_j (BIG_j ×up δ_hi,j)` and `(0.5 ×up h_max) ×up S ×up S` | USED BY THE PROOF (necessity not shown; first- and second-order displacement terms) | Lean (`certified_descent_fp` consumes exactly these); the `h_max(Σ\|δ\|)²` route makes the quadratic coefficient LOOSE for sparse `H` (a Frobenius or row-sum bound would be tighter) — the formula as written is the one proved |

### Group 15: every place the design text had to change

*(2026-12-14; covered by the `79475b9bb` review)*

1. **Model strengthening (15a, not a formula change):** Claim AX is NOT provable from the group-9
   Higham fields alone — the exact-relative error leaves a second-order `u²(\|s\|+\|t\|)/(1−u)`
   deficit that the formula's `η` cannot absorb. Added as the extension `FPModelR extends FPModel`
   (`FPModel` itself untouched: as of `5303d13ea` byte-identical to `0834a1a3a`; later commits edit only its comments and docstrings): the round-to-nearest
   half-ulp-of-the-RESULT laws `fl_err_res` and `fl_add_err_res` — true of binary64
   round-to-nearest-even with gradual underflow; FALSE under flush-to-zero / denormals-are-zero
   (the approved scope wording) — with inhabitant `trivialModelR extends trivialModel`.
2. **Review check item 1 (snap case `c_j`): PROVED** — `c_j = succ(\|fl(x⁺_j − s_j)\|)` bounds
   `\|b − s_j\|` for EVERY real snap value `b`, by Claim OUT with `pred(v) = −succ(−v)` and
   `fl(−x) = −fl(x)`; no representability of `b` is needed (`axpyC_ge`).
3. **Review check item 2 ("addition is exact when subnormal"): the form the proof needs** is
   `\|fl(a+b) − (a+b)\| ≤ u·\|fl(a+b)\|` for doubles `a`, `b` — no absolute term relative to the
   ROUNDED value (`fl_add_err_res`). With it the AXPY `η` has factor-2 slack; without it (half-ulp
   law with `η/2` on both operations) the `η` is consumed exactly, so the claim is used but not
   indispensable to AX at the written constant.
4. **Review check item 3 (`r_j·η` with `r_j + 1` summands): PROVED sufficient** — the `(r_j+1)`-th
   summand `g_j` enters exactly and additions carry no absolute term (`fl_add_err`), so only the
   `r_j` products contribute, `(1+θ)·r_j·η/2 ≤ r_j·η`; and `r_j·η` needs NO rounding (exact for
   `r_j < 2⁵³`). `Γ(r_j+1)` (not `Γ(r_j)`) is confirmed required (`rowGHat_err`).
5. **The `α ×dn α` decision (15c): PROVED SOUND as written, no guard** — `certP_ge` covers
   `α ×dn α = pred(0) = −η`; the shape differs from the two refuted ones (`ft_T2_wrong_sign`,
   `chi_term_wrong_sign`) because the rounded product MULTIPLIES `κ_hi` instead of dividing a
   positive bound, so Claim OUT's `α ×dn α ≤ α²` is exactly what an upper endpoint against a
   negative `κ_hi` needs.
6. **`α_s` (15d): REFUTED as written, GUARDED** — `(−γ_hi) /dn κ_hi` can be `pred(0) = −η < 0`
   when the quotient underflows (`alphaSRaw_wrong_sign`; `trivialModelR` witness
   `alphaSRaw_neg_example`), violating the rule's `0 ≤ α_s` admissibility and allowing a returned
   negative moving step. Guard: `α_s := max(0, ·)` (equivalently refuse `α_s < 0`); with it
   admissibility and all step-rule properties are proved (`alphaS_bounds`,
   `computedInputs_admissible`).
7. **Orientation as a stated hypothesis (15d):** `α_c ≥ 0` needs `γ̂ ≤ 0` (as the ideal layer
   already documented); it is a hypothesis of `computedInputs_admissible`, discharged in branch (b)
   by the formula fact `γ̂ ≤ γ_hi` (`gammaHiF_ge_dotFl`). Likewise `κ_lo ≤ κ̂` is the formula fact
   `kappaLoF_le_dotFl`, not an assumption about the data.
8. **`CERT`'s finiteness clause and the rule's non-finite refusals** have no counterpart in the
   no-overflow model; as in groups 14b/14c/14f they only narrow the defined cases, so omitting them
   cannot make a proved defined case unsound. *(2026-12-21: `CERT`'s clause now has a counterpart in
   the value-level theorems of group 15c.)*

### Group 16 — permitted wording (from the G16 scoped re-review, 2026-12-14; replaces the first review's paragraph)

> Group 16 proves conditional floating-point schemas in an abstract RNE, gradual-underflow, unbounded-exponent model, transferring to binary64 only for strict-environment, no-overflow executions. For PO-L2a, Lean proves the serial upward prefix invariant, includes the diagonal `fl(dot − 1)` error through its `m+1`-term BK-DOT bound, and composes the row-level contracts with the errata-G16-guarded INV conversion; a non-refused result is strictly positive, certifies basis nonsingularity, and is a singular-value lower bound. The result remains conditional on outward `P_jk` and norm readings, and no C++ rF implementation is proved. For CONG-FP, Lean constructs `e_y` from the outward `ν_Sβρ_π` term and an upward ℓ1 aggregation of BK-DOT errors. It also proves that the proposed conservative enclosure `z_w +up ((2u ×up |w_q|) +up η)`, with `w_q = fl(ŷ_q+1)`, closes the stored-vector rounding gap; this formula is a design proposal, not part of the cited design text. The stored CONG theorem still requires the caller’s `λ_lo ≥ 0` guard and certified rank, operator-norm, residual, curvature, pivot, `P_i`, and stored-norm readings. No C++ rF or CONG implementation is proved.

*Note (2026-12-14, after sign-off):* the paragraph above is the scoped re-review's updated permitted wording, installed verbatim. Since that review, the `z_w +up ((2u ×up |w_q|) +up η)` enclosure it calls a design proposal has been adopted as design erratum G20 (2026-12-14): `z_hi := z_w +up ((2u ×up |w_q|) +up η)` on the STORED vector, `w_q = fl(ŷ_q + 1)`; a tighter addition-specific enclosure via `fl_add_err` exists and is a possible later tightening, not implemented.

*Review status:* group 16 (16a–16c) is REVIEWED 2026-12-14 — independent review @ `cfaa2e490`; scoped re-review @ `a8b752efa`, SIGNOFF yes. "Reviewed" means the statements and prose are faithful as scoped, nothing more. Both headline theorems are CONDITIONAL SCHEMAS (PROCESS rule 3) over per-row reading hypotheses: no C++ procedure is covered, and none may be called "closed" or "proved for the solver".

### Group 16a (PO-L2a-INV: the streaming invariant, and its composition with the final conversion) — REVIEWED 2026-12-14 (independent review @ `cfaa2e490`; scoped re-review @ `a8b752efa`)

*(2026-12-14)* T-LU r5 §3.2 (rF, "INV-FP on the nucleus, streamed") with §7 and the PO file's
PO-L2a: the loop invariant "after processing rows `1..j` (each with up to two refinement steps,
the accepted `ẑ_j` being whatever was last computed), `ρ_acc ≥ Σ_{i≤j}‖r_i‖²` and
`ξ_acc ≥ Σ_{i≤j}‖ẑ_i‖²` in outward arithmetic, with `r_i` the EXACT residual of the accepted row
(computed residual + BK-DOT error); at the end
`σ_lo := (1 −dn sqrt_up(ρ_acc)) /dn sqrt_up(ξ_acc) ≤ σ_min(B)`". The refinement loop is invisible
to the invariant — each accepted row is just another `X̂` row — so nothing is assumed about how
the accepted rows were produced. The design's streaming form is SOUND as stated — nothing to
refute: every accumulation operation is UP-rounded (`x ×up x ≥ x²`, `+up ≥ +` by Claim OUT, any
sign), so the `pred`-of-an-underflowing-product trap of groups 13d/14e/15d (a DOWN-rounded square)
cannot arise. `BandFp.lean`.

[CHANGED 2026-12-14, G16 review] `po_l2a_sound` is the mathematical lower-bound statement only:
its conversion (`streamSigmaLo`) lacks errata G16's final `σ_lo > 0` guard, so it may return
`σ ≤ 0`. It is NOT the complete executable PO-L2a; that is `po_l2a_guarded_sound` (group 16c).
Its per-row hypotheses are reading contracts, not concrete kernels: the diagonal residual entry is
`fl(dot − 1)`, whose error needs the `m + 1`-term bound (group 16c), and the BK-DOT/BK-NRM
readings need the `2²⁶` cap.

| Lean name | Statement | Verdict | Notes / added hypotheses |
|---|---|---|---|
| `FPModel.sqStreamFrom`, `FPModel.sqStream` | the streamed accumulator, one row at a time: `acc := acc +up (x ×up x)` from `0` | definition | — |
| `sqStream_append` | row-by-row maintenance: streaming further rows folds on from the current accumulator | proved | definitional (`List.foldl_append`) |
| `sqStreamFrom_ge`, `sqStream_ge` | **the loop invariant**: after any prefix of rows the accumulator dominates its start value plus the exact sum of squares of the readings so far | proved | no sign or size assumed of any reading |
| `sqStream_ge_sum_sq` | valid per-row readings (`f j ≥ g j ≥ 0`) give `Σ_j (g j)² ≤` the streamed accumulator | proved | — |
| `rowReading_ge` | the per-row reading (T-LU r5 §3.3's residual pattern): `‖r‖ ≤ a +up b` for the EXACT residual `r` when the computed `r̂` has componentwise error `≤ ê` and `a ≥ ‖r̂‖`, `b ≥ ‖ê‖` | proved | a conditional bridge, not a BK-DOT construction. `nrm2_sound` discharges `a`, `b` for concrete `nrm2_hi` readings (finite-double entries, length `≤ 2²⁶`); the componentwise error of the concrete residual — diagonal `fl(dot − 1)` included — is `rowResidFl_err` (group 16c, `m + 1 ≤ 2²⁶`) |
| `frobSq_rows`, `row_residual_eq` | `‖M‖_F² = Σ_j ‖row_j‖²`; row `j` of `X̂B − I` is the design's `Bᵀẑ_j − e_j` | proved | helpers |
| `po_l2a_sound` | stream + UNGUARDED conversion in one theorem: streamed `ρ_acc := Σup_j (a_j +up b_j)²up`, `ξ_acc := Σup_j ξ_j²up` from per-row readings, converted by `streamSigmaLo`; a non-refused `σ_lo` certifies `B` nonsingular and `σ_lo ≤ σ_min(B)` | proved — CONDITIONAL SCHEMA | [CHANGED 2026-12-14, G16 review] NOT the complete executable PO-L2a (`σ_lo` may be `≤ 0`; see `po_l2a_guarded_sound`). Hypotheses: per row `j`, componentwise `\|r̂_jk − (Bᵀẑ_j − e_j)_k\| ≤ ê_jk` and readings `a_j ≥ ‖r̂_j‖`, `b_j ≥ ‖ê_j‖`, `ξ_j ≥ ‖ẑ_j‖` — analytic reading invariants; no-overflow execution. `m = 0` makes `hσ` absurd (the conversion refuses). Composes `sqStreamFrom_ge` + `rowReading_ge` + `streamSigmaLo_sound` |

### Group 16b (CONG-FP: the constructed `e_y`) — REVIEWED 2026-12-14 (independent review @ `cfaa2e490`; scoped re-review @ `a8b752efa`)

*(2026-12-14)* PO-1(a)'s `e_y := ν_S·β·ρ_π + E_dot`, CONSTRUCTED (group 14k took the total
`‖y − ŷ‖ ≤ e_y` as one hypothesis). Both stated pieces are built in outward arithmetic — only
up-rounded multiplies and adds of non-negative readings, so none of the refuted
`pred`-of-a-rounded-product shapes can arise. No residual `e_y` hypothesis remains in
`cong_fp_constructed`. HONEST BOUNDARY: the design writes the `E_dot` piece as ONE scalar without
stating how the componentwise values aggregate; constructed here as the up-rounded ℓ1 dominance
`Σup_i ê_i ≥ ‖ê‖₂` — sound, slightly loose (an ℓ2 aggregation through `nrm2_hi` of the computed
`ê_i` would be tighter but needs their representability, which the design does not state).
`CongFp.lean`.

[CHANGED 2026-12-14, G16 review] `cong_fp_constructed` is a CONDITIONAL SCHEMA: it remains
conditional on certified rank, operator-norm, residual, curvature, pivot, `P_i` and `z_hi`
readings, and no C++ CONG implementation is proved. `congLam` is TOTAL — it does not model the
`λ_lo < 0 ⇒ UNDEFINED` refusal; that refusal is the CALLER's guard (`hlam0`). The `z_hi`
hypothesis bounds the EXACT `ŷ + e_q`: the concrete `nrm2_hi` of the STORED vector (entry `q`
replaced by `fl(ŷ_q + 1)`) does NOT qualify by itself — group 16c's `cong_fp_constructed_stored`
closes that step with the enclosure adopted as errata G20. Every remaining hypothesis of `cong_fp_constructed`:

| Hypothesis | Classification | Meaning / implementation source |
|---|---|---|
| `M : FPModel` | model axiom package | RNE binary64, gradual underflow, unbounded exponent; code transfer only with no overflow and `FpEnvGuard` |
| `hm : m ≤ 2²⁶` | code-checkable guard | required for Γ / BK-DOT |
| `hB : IsUnit B.det` | analytic assumption | exact basis nonsingularity; should come from certified rank evidence |
| `hP` | analytic reading invariant | each `P_i ≥ Σ_l \|S_li π̂_l\|`; discharged only if the outward absolute-product sum is implemented as specified |
| `hlam0 : 0 ≤ λ_lo` | code-checkable guard | the binding G17 refusal condition — the caller's |
| `hlamle : λ_lo ≤ λ` | analytic assumption | validity of the tracked curvature lower reading |
| `hM` | analytic assumption | `λ` is a true curvature bound for the exact `M_s` |
| `hq : y_q ≠ 0` | analytic assumption | exact pivot nonzero; not checkable from a rounded pivot, needs certified basis/rank reasoning |
| `hνS0 : 0 ≤ ν_S`, `hβ0 : 0 ≤ β` | code-checkable guards | signs of the operator-norm and inverse-norm readings |
| `hνS`, `hβ` | analytic assumptions | `ν_S` bounds the exact operator norm of `Sᵀ`; `β` bounds `‖B⁻¹‖₂` |
| `hρ` | analytic reading invariant | `ρ_π` bounds the exact solve residual |
| `hz` | analytic reading invariant | `z_hi` bounds the exact `‖ŷ + e_q‖₂` (see group 16c for the stored-vector form) |
| `x` | universal test vector, not a premise | makes the conclusion a matrix curvature bound |

| Lean name | Statement | Verdict | Notes / added hypotheses |
|---|---|---|---|
| `vn_le_sum_abs`, `sumUpList`, `sumUpList_from_ge`, `sumUpList_ge` | `‖v‖₂ ≤ Σ\|v_i\|`; the up-rounded serial accumulation dominates the exact sum | proved / definition | helpers |
| `dotFl_err_le_eDot` | BK-DOT packaged over `FPModel`: a plain serial `K ≤ 2²⁶`-term dot errs by `≤ E_dot(K, P)` for any `P ≥ Σ\|a_k b_k\|` | proved | `dotFl_err` + the `eDot` formula (the group 15b `FPModelR` packaging, restated over `FPModel`) |
| `FPModel.congEy` | the constructed `e_y := ((ν_S ×up β) ×up ρ_π) +up Σup_i ê_i` | definition | rule-(i)-clean: no division, no down-rounding |
| `congEy_ge` | `‖y − ŷ‖ ≤ e_y` for the true `y = Sᵀπ_p` and ANY `ŷ` with componentwise error `≤ ê`: propagation (`cong_err`) + `E_dot`, composed | proved | hypotheses: `B` nonsingular, `ν_S, β ≥ 0` operator-bound readings, `ρ_π` residual reading, componentwise `\|ŷ_i − (Sᵀπ̂)_i\| ≤ ê_i` |
| `cong_fp_constructed` | the CONG obligation with `e_y` built: `ŷ_i := fl((Sᵀπ̂_p)_i)` (plain serial dots), `ê_i := E_dot(m, P_i)`; the computed `λ′_lo` (14k's adopted sequential form) is a valid curvature bound for the swapped `GᵀM_sG` | proved — CONDITIONAL SCHEMA | every hypothesis is classified in the table above; NO residual `e_y` hypothesis; the `λ_lo ≥ 0` refusal is the caller's guard (`congLam` is total); no C++ procedure covered. Consistency model: `cong_fp_constructed_consistent` |

### Group 16c (the G16 review fix round: the guarded PO-L2a, the two rounded steps, consistency models) — REVIEWED 2026-12-14 (independent review @ `cfaa2e490`; scoped re-review @ `a8b752efa`)

*(2026-12-14, [CHANGED 2026-12-14, G16 review])* Four dispositions of the group-16 review.
(1) **Errata G16 (binding)**: the final computed `σ_lo` must be finite and strictly positive, else
UNRESOLVED — a down-rounded quotient of positives can be `pred(0) = −η`. Added as a NEW guarded
definition (`streamSigmaLoGuarded`); the reviewed `streamSigmaLo` (14g) and `po_l2a_sound` (16a)
are UNCHANGED, so no reviewed theorem is affected. (2) **The diagonal residual's rounded `−1`
step** (item 4, PROVED): the `−1` is one more serial term, so the entry's error is BK-DOT with
`m + 1` terms and absolute sum `+ 1` (`dotFl_sub_one_err`, group 9's `Ĝ` diagonal), packaged as
`E_dot(m + 1, P)`. (3) **CONG's rounded `ŷ_q + 1` formation** (item 4, PROVED against the enclosure
now adopted as errata G20): from `fl_err` alone, `|fl(x) − x| ≤ 2u·|fl(x)| + η`, so
`z_hi := nrm2_hi(w) +up ((2u ×up |w_q|) +up η)` for the stored `w` encloses the exact
`‖ŷ + e_q‖`; the design wrote only `nrm2_hi(ŷ + e_q)`; [CHANGED 2026-12-14] this formula is adopted as design erratum G20 (2026-12-14): `z_hi := z_w +up ((2u ×up |w_q|) +up η)` on the STORED vector, `w_q = fl(ŷ_q + 1)`; a tighter addition-specific enclosure via `fl_add_err` exists and is a possible later tightening, not implemented. (4) **Consistency models** (PROCESS rule 5) in `trivialModel`, and
the LOGICAL COUNTERMODEL for the unguarded conversion. `BandFp.lean`, `CongFp.lean`,
`G16Models.lean`.

Edge examples, documented and NOT Lean theorems (the `BandFp.lean` group-16c docstring has the
full values): the review's binary64 one-row check (`B = X̂ = [1]`, `ρ_acc = 14η` subnormal,
`σ_lo = 0x1.ffffffffffff6p-1 > 0`), reproduced in a Python binary64 transcription of the
primitives; and the binary64 OVERFLOW path `ξ_acc = +∞ ⇒ div_dn(num, +∞) = pred(0) = −η`, which
the divisor-finiteness and final guards catch. In binary64 without overflow, once the numerator
guard passes, `σ_lo` is a positive normal number (hand reasoning, not formalized); in the
unbounded-exponent model, large `ξ` readings drive the quotient below `η` (formalized:
`streamSigmaLo_unguarded_neg`).

Every remaining hypothesis of `po_l2a_guarded_sound` (and, after `rowResidFl_err` discharges
`herr`, of `po_l2a_guarded_concrete`):

| Hypothesis | Classification | Meaning / implementation source |
|---|---|---|
| `M : FPModel` | model axiom package | RNE binary64, gradual underflow, unbounded exponent; code transfer only with no overflow and `FpEnvGuard` (FTZ/DAZ cleared) |
| `herr` | analytic reading invariant | componentwise `\|r̂_jk − (Bᵀẑ_j − e_j)_k\| ≤ ê_jk`; DISCHARGED for the design's computed residual by `rowResidFl_err` (`po_l2a_guarded_concrete`) |
| `hm : m + 1 ≤ 2²⁶` (concrete form only) | code-checkable guard | the term cap for the diagonal `fl(dot − 1)` (`m + 1` terms) and for Γ |
| `hP` (concrete form only) | analytic reading invariant | `P_jk ≥ Σ_l \|B_lk ẑ_jl\|`, `+ 1` on the diagonal; discharged only if the outward absolute-product sum is implemented as specified |
| `ha : a_j ≥ ‖r̂_j‖` | analytic reading invariant | the concrete `nrm2_hi(r̂_j)` qualifies by `nrm2_sound` (finite-double entries, `m ≤ 2²⁶`) |
| `hb : b_j ≥ ‖ê_j‖` | analytic reading invariant | the concrete `nrm2_hi(ê_j)` qualifies by `nrm2_sound` |
| `hξ : ξ_j ≥ ‖ẑ_j‖` | analytic reading invariant | the concrete `nrm2_hi(ẑ_j)` qualifies by `nrm2_sound` |
| `hσ` | code-checkable guard | the guarded conversion returned `some σ`: exactly `ξ_acc > 0`, `1 −dn sqrt_up(ρ_acc) > 0`, `sqrt_up(ξ_acc) > 0`, `σ_lo > 0` (plus, outside the model, their finiteness) |
| `m ≥ 1` | NOT a hypothesis | `m = 0` makes `hσ` absurd (`ξ_acc = 0`): the empty nucleus is refused, whereas other rank paths use `σ = +∞` — the caller handles it |

| Lean name | Statement | Verdict | Notes / added hypotheses |
|---|---|---|---|
| `FPModel.streamSigmaLoGuarded` | the errata-G16-guarded conversion: `ξ_acc > 0`, numerator `> 0`, `sqrt_up(ξ_acc) > 0`, `σ_lo > 0`, else UNRESOLVED (`none`) | definition | the divisor test never fires in the model (`ξ_acc > 0` implies it); kept to mirror the contract, where it is the divisor's FINITENESS test |
| `streamSigmaLoGuarded_eq_some_iff` | guarded `= some σ` ⟺ unguarded `= some σ` and `σ > 0` | proved | — |
| `streamSigmaLoGuarded_refuses` | an unguarded `σ ≤ 0` makes the guarded conversion UNRESOLVED | proved | the guard is load-bearing (witness `streamSigmaLo_unguarded_neg`) |
| `streamSigmaLoGuarded_sound` | a non-refused guarded `σ_lo` is `> 0`, certifies `B` nonsingular and `σ_lo ≤ σ_min(B)` | proved | through `streamSigmaLo_sound` |
| `po_l2a_guarded_sound` | **PO-L2a, the complete executable form** (stream + GUARDED conversion): `σ_lo > 0`, `B` nonsingular, `σ_lo ≤ σ_min(B)` — fit for BAND's `K` (`band_window`'s `0 < σ_lo`) | proved — CONDITIONAL SCHEMA | hypotheses classified in the table above; no C++ procedure covered. Consistency model: `po_l2a_guarded_consistent` |
| `dotFl_sub_one_err_le_eDot` | `\|fl(dot − 1) − (Σ a_k b_k − 1)\| ≤ E_dot(K + 1, P)` for `P ≥ Σ\|a_k b_k\| + 1`, `K + 1 ≤ 2²⁶` | proved | from `dotFl_sub_one_err` (group 9) |
| `FPModel.rowResidFl`, `FPModel.rowResidErr` | the design's computed residual entry (`fl(dot − 1)` on the diagonal, the plain serial dot elsewhere) and its reading (`E_dot(m + 1, P)` / `E_dot(m, P)`) | definition | — |
| `rowResidFl_err` | the concrete residual's componentwise error, diagonal `−1` rounding included | proved | `m + 1 ≤ 2²⁶`; `P_jk` reading |
| `po_l2a_guarded_concrete` | `po_l2a_guarded_sound` with `r̂` the design's computed residual and `ê` its BK-DOT reading — `herr` DISCHARGED | proved — CONDITIONAL SCHEMA | remaining: `hm`, `hP`, `ha`, `hb`, `hξ`, `hσ` (table above). Consistency model: `po_l2a_guarded_concrete_consistent` |
| `fl_err_computed` | `\|fl(x) − x\| ≤ 2u·\|fl(x)\| + η` | proved | from `fl_err` (`u ≤ ½`); no representability needed |
| `vn_add_single_le_stored` | `‖ŷ + e_q‖ ≤ ‖w‖ + 2u·\|w_q\| + η` for the stored `w` (`ŷ` with entry `q` = `fl(ŷ_q + 1)`) | proved | — |
| `FPModel.congZhi`, `congZhi_ge` | the `z_hi := z_w +up ((2u ×up \|w_q\|) +up η)` of errata G20 encloses `‖ŷ + e_q‖` given `z_w ≥ ‖w‖` | definition / proved | [CHANGED 2026-12-14] adopted as design erratum G20; a tighter `fl_add_err` enclosure is a possible later tightening |
| `cong_fp_constructed_stored` | `cong_fp_constructed` with `hz` on the exact `ŷ + e_q` REPLACED by a reading `z_w ≥ ‖w‖` of the STORED vector, `z_hi := congZhi z_w w_q` | proved — CONDITIONAL SCHEMA | otherwise `cong_fp_constructed`'s hypotheses (table in 16b); `hzw` is an analytic reading invariant (`nrm2_sound` for concrete `nrm2_hi(w)`). Consistency model: `cong_fp_constructed_stored_consistent` |
| `triv_guarded_one_row`, `po_l2a_guarded_consistent`, `po_l2a_guarded_concrete_consistent` | consistency models (PROCESS rule 5): `trivialModel`, `m = 1`, `B = X̂ = [1]`; every hypothesis holds and the GUARDED conversion returns `some σ`, `σ > 0` | proved | NOT exercised: genuine rounding (`trivialModel` rounds exactly), binary64 underflow, `m > 1` (several rows, off-diagonal residual entries), nonzero residuals, loose readings, the refusal path (see the witness below), overflow |
| `cong_fp_constructed_consistent`, `cong_fp_constructed_stored_consistent` | consistency models: `m = k = 1`, `B = S = M_s = [1]`, `p = q = 0`, `π̂ = [1]`, `P = 1`, `ν_S = β = 1`, `ρ_π = 0`, `λ_lo = λ = 1`, `z_hi = 2` (stored form: `z_w = 2`, `w = [2]`) | proved | NOT exercised: genuine rounding, underflow, `k > 1` (ℓ1 aggregation over several components), nonzero residuals (`ρ_π = 0`), loose norm bounds, a non-trivial `msG`, `λ_lo = 0` and the caller's `λ_lo < 0` refusal, the positivity of `λ′_lo` (not computed), overflow |
| `streamSigmaLo_unguarded_neg` | in `trivialModel`, valid readings (`B = [η]`, `X̂ = [η⁻¹]`, `ρ_acc = 0`, `ξ_acc = η⁻²`) make the UNGUARDED conversion return `some σ`, `σ < 0`; the guarded one refuses | proved — LOGICAL COUNTERMODEL | not a binary64 execution (`ξ_acc = η⁻²` overflows); the binary64 analogue is the `ξ_acc = +∞` path (hand reasoning). No C++ rF exists, so no shipped-behaviour claim |

### Group 17 (the two-phase kernel: phase 1, basis layer, drift, resets, entry) — REVIEWED 2026-12-21 (independent statement review @ `b499bb8f1`; the `TermRep` row @ `e0b4c3704`; the `EntryLabels` row @ `19aeef4b4`; the `PricingLink` row @ `6935fbf48`; the seven rows from `TermZero` to `TermQpModels` @ `f0700080c`; the `TermQpRepeat` row @ `6d639c426`; the `RebasisStart` row @ `4f9695a47`; the `TermQpPhaseOne` and `TermQpFront` rows @ `4c2bf643b`; the `MultiplierBound` row @ `659b10c28`; the `SlopeBound` row @ `092a9bc3c`; the `PhiConvert` row and the two events of the `LuCert` row @ `c909c3311`; the statements of 2026-12-22 in `LuCert` and `MultiplierBound`, the changed event `warm` included, listed in the two notes of that date, REVIEWED 2026-12-22 @ `c6865400d` and @ `3e761b6eb`)

*(2026-12-21)* Statements that the rules of the two-phase active-set kernel rest on, proved before the kernel
code exists. Independent automated readers compared each statement with the design; "reviewed" means that the statements
and docstrings say what the design says, within the scope given here, and nothing more. No C++ procedure is
covered by this group. Several corrections follow a reader's own proposal: the countermodels of `TermRep` and
the statements about a pricing pass were therefore read by a second reader, the others only by the reader that
proposed them.

*(2026-12-21)* The last cross-read, of `d1dafd21a`, ends with "SIGNOFF: no (1 blocking finding: run_is_path)".
That theorem was to show that the two pricing models agree, but its statement did not tie the path of the
label model to the run. The same cross-read found `segment_solves_le` faithful. `b499bb8f1` removes
`run_is_path`, on which no other theorem rested, and changes no other statement. So no blocking finding is
open, and the review holds for everything that remains. What that theorem was meant to say is proved since, in
one direction, in `PricingLink`: a run of the model of a pass in which a restart empties the ineligible set, as the
rule says, is mapped, event by event, to a path of the label model, for candidates that are unpinned and nonbasic
or superbasic. The label model also has paths that are no run.

*(2026-12-21)* `TermRep` changed after that review and was read again @ `e0b4c3704` (see the record of groups 10b
and 17 above): an epoch now needs finitely many stationary values, not points, and for two small
quadratic programs a run to a terminal state at a solution is proved from every state that satisfies the
invariant and the condition `P` of `Enabled`.

*(2026-12-21)* `EntryLabels` changed after that review and was read again @ `19aeef4b4` (see its record above). The
entry now also treats inherited nonbasic labels at an infinite side: such a label moves to the other side if
that is finite, else the variable becomes superbasic. So, under the two hypotheses named in the table, no
variable is nonbasic at a side that does not exist after the entry and through phase 1. In `Phase1Labels` and
`LuCert` only docstrings changed.

*(2026-12-22)* **Changed: the event `warm` of the refresh rule.** It took the scale factor `s =
ρ_s ×dn γ_s`, rounded down (`weylBound`). A program whose scale factors are powers of two has the
exact product and uses it, and its sharper bound was not covered. The event now takes any `s ≤
ρ_s·γ_s` with the bound `weylAt`, which refuses `s ≤ 0`. Every former event is still one
(`Step.warm_rounded`), `Step.carried` is the case of the exact product, and `refresh_invariant`
keeps its text and holds for more runs. No statement is retired or weakened. Added on the same
day: `Step.warm_rounded`, `Step.carried`, `Refresh.allSlack_order`, `all_slack_order` and
`refresh_carried_consistent` in `LuCert`; `dHat_err_eDot`, `absSum_ge` and `residual_ge` in
`MultiplierBound`; `weylAt` and `weylAt_sound` in `WeylFp` (group 14f). The review of `LuCert` of
2026-12-21 does not cover the changed event; that of 2026-12-22 does (see the record).

*(2026-12-22)* A second set removes the hypotheses on computed norms:
`FPModel.sumSquares_bounds_any`, `FPModel.nrm2Hi_any` and `FPModel.abs_sub_le_succ` in
`FpKernels`; `FPModel.nrm2HiV_any` and `residual_prog` in `MultiplierBound`; `FPModel.diff_norm`
in `WeylFp`; `Refresh.Step.carried_diff` and the example `refresh_carried_two` in `LuCert`. The
proof of `sumSquares_bounds` never used that the numbers are stored doubles, so the upper bound of
a computed norm also holds for entries that were stepped up. With it the `ε` of a carried bound
and the residuals of an exchange are proved for the numbers a program computes, in the model.
Reviewed on the same day (see the record).

Five kinds of result, not to be confused:
- *real arithmetic or `FPModel`*: `PhaseOneArith`, `Phase1RT`, `SnapBox`, `PhiConvert`, `LuCert`,
  `KernelTerminal`, `MultiplierBound`, `SlopeBound`. The exponent range is unbounded, so overflow is
  outside the statements;
- *exact real arithmetic*: `PriceScale`;
- *the 53-bit grid*: `TwoSum` proves exactness for every nearest rounding with subnormals, without overflow. It
  cannot be derived from the laws of `FPModel` (`twosum_not_from_FPModel`);
- *abstract machines*: `TermRep`, `TermZero`, `ResetModel`, `Phase1Labels`, `EntryLabels`, `RebasisStart`,
  `PricingRestart`, `PricingLink`, `DriftModel`, `RepairInput`, and the refresh rule in `LuCert`. Numerical
  outcomes are free choices within the stated hypotheses. That the code follows the machine is not proved.
  `EntryLabels` also has exact linear algebra;
- *the machine on a quadratic program, exact arithmetic*: `TermQp`, `TermQpReach`, `TermQpTest`, `TermQpLeast`,
  `TermQpEpochs`, `TermQpRepeat`, `TermQpPhaseOne`, `TermQpFront`, `TermQpModels`. That the code follows it is
  not proved either.

| Module | Main results | What it says | Scope and hypotheses |
|---|---|---|---|
| `PhaseOneArith` | `reentry_event_bound`, `reset_arith`, `headroom_arith`, `sigma_ind_scaled_le`, `ascent_telescope`, `twosum_exact_decision` | counting bound for capped events; at most `√(M/5)` resets when their gaps fit in a budget `M`; the constants of the tolerance budget leave room for `n ≤ 12000`; a scaled lower bound on `σ_min` from the 1-norm of the inverse; the ascent budget telescopes | self-contained lemmas. `twosum_exact_decision` takes exactness as a hypothesis; `TwoSum` proves it for nearest rounding on the grid |
| `Phase1RT` | `search_ends_passing`, `pivot_passes`, `held_sides`, `clamp_reread`, `stays_in_box` | for an eligible entering variable the two-pass ratio test ends at a finite step, at a basic variable that passed the element test or at a side or breakpoint of the entering variable itself; every exchange pivot is at least `τ` in magnitude; sides that were held stay held after the clamped step, and a point in the box stays in it; after a clamped step the residual of a row differs from its shift by a bounded amount | one phase-1 iteration; rounding monotone with `fl 0 = 0`; the inner difference is assumed not to overflow; residuals in `clamp_reread` are exact |
| `SnapBox` | `snap_box_consistent`, `window_ordered`, `window_inf`, `centre_rep` | a box crossed by at most the tolerance is snapped to one point within the tolerance of both sides; the trust-region window cannot cross | finite sides are doubles; the half-width is not negative |
| `TwoSum` | `twoSum_exact`, `twosum_decision`, `window_rounds_inward` | the entry decision `l − u ≤ t` is exact; an example in which the window rounded to nearest is smaller than the exact one, so infeasibility in it does not carry over (it can also be larger, `nearest_side_outside`) | `l`, `u`, `t` are doubles; operands in the order `(l, −u)`; no overflow; subnormals kept |
| `WindowInward` | `window_up_inward`, `window_lo_inward`, `window_inward_ordered`, `window_inward_zero`, `window_inward_feasible`, `gridFloor_add`, `gridCeil_sub`, `gridFloor_add_over`, `gridCeil_sub_over`, `window_up_over`, `window_lo_over`; examples `nearest_side_outside`, `inward_excludes_reals` | added and REVIEWED 2026-12-22 (the record is above). The upper side is rounded down to the grid, the lower side up. For each side separately: every point of the stored window lies in the box and in the exact window, and every grid point of these lies in the stored window. The window contains its centre, so it is never empty, and with half-width `0` it is the centre alone. A feasible point carries over to the exact window; infeasibility carries over for grid points only. The sides from TwoSum: the rounded sum, or its neighbour towards the centre if the error term says that the sum went outward. If the step `s − c` of TwoSum overflows, the side is the neighbour, so a program must write "`s` if `e ≥ 0`, else the number before `s`" and not test `e < 0` (upper side; for the lower one "`s` if `e ≤ 0`, else the number after `s`"). If the sum itself overflows, the largest finite double takes its place | the centre is a double in the box, the half-width is not negative (a double for `gridFloor_add` and `gridCeil_sub`); box sides may be infinite; subnormals kept. A finite error term is an assumption of `gridFloor_add` and `gridCeil_sub`; a finite sum does not give it. The hypotheses of the other four stand for the two overflows; that a program overflows only under them is not part of the model. That no other step of TwoSum overflows is an argument on paper, in the module. No code is claimed to compute the window in this way |
| `PhiConvert` | `po_l2a_phi`, `po_l2a_phi_ordered`, `RowReading.sound`, `sigmaOfPhi_sound`; limit `frobConvert_needs_frob`; `third_trigger_implied` | the guarded reading by approximate inverse rows returns `σ` with `σ·‖B⁻¹‖_F ≤ 1`, so `(1 /up σ) /up σ` bounds `‖B⁻¹‖_F²`; the way back from a bound to a `σ` of the same kind; a refresh trigger on `σ` that follows from the one on the bound and its estimate | needs what the reading proves: for a `σ` that is only at most `σ_min(B)` the statement is false and the factor `m` is needed (`frobConvert_needs_frob`, a LOGICAL COUNTERMODEL); the upper readings of the norms are hypotheses; at most one entry for each row and column, in any order; no overflow; that the estimate is close to the true norm is not claimed; the instance `rowReading_consistent` is degenerate |
| `LuCert` | `slack_red_signed`, `nucleusConv_sound`, `po_l1_lusol`, `Refresh.refresh_invariant`; added 2026-12-22: `Refresh.Step.carried`, `Refresh.Step.carried_diff`, `Refresh.Step.warm_rounded`, `all_slack_order`, `Refresh.allSlack_order` | with slack columns `±e_i`, a bound for the nucleus gives one for the basis; a lower bound on `σ_min` from triangular factors with a certified residual; from a start without a bound, the refresh rule never stores an unsound one, whether a reading is converted with the dimension as a factor or, for a reading by rows, without it; a bound may be carried to a changed and rescaled matrix with any positive scale factor not above `ρ_s·γ_s`, the exact product included; the all-slack basis, with its columns in any order, has `‖B⁻¹‖_F² = m` and `‖Bv‖ = ‖v‖`, whatever event led to it | how bounds on the inverses of the triangular factors are computed is not modelled; the reading from factors is switched off in the rule; when a reading is due is not modelled; that the program has the scale factor and the scaled entries exactly is a hypothesis of a carried bound; that its `ε` bounds the norm of the difference is proved for a list of at most `2²⁶` differences, each rounded up (`Refresh.Step.carried_diff`); the instance `refresh_carried_consistent` is degenerate, `refresh_carried_two` has dimension two and no rounding |
| `RepairInput` | `slack_isLib`, `round_spec`, `rounds_le`, `slacks_first_needed`, `remove_ne_fails` | with slacks selected first a repair round removes structural columns only, and there are at most as many rounds as structural columns at the start; without that order a round can remove nothing | the library facts are hypotheses; `rounds_le` assumes that every round names a column; that a rejected basis names a column is not derived |
| `KernelTerminal` | `depblk_guard_sound`, `depblk_guard_fp`, `depblk_zero_tol_fp`, `snapped_kkt`, `label_sound_snapped`, `label_sound_hull` | the guard for a skipped blocker is sound, and as computed it never holds at tolerance zero; the multiplier of a snapped variable, of either sign, splits into two valid ones; infeasibility of a box carries over to boxes inside it | computed rate and residual are given numbers |
| `MultiplierBound` | `zt_defect`, `rhoHi_ge`, `mult_err`, `mult_err_cheap`, `neg_certified`, `pos_certified`, `certified_iff`, `slack_err`, `mult_scaled`, `slope_err_exact`; added 2026-12-22: `dHat_err_eDot`, `absSum_ge`, `residual_ge`, `residual_prog`; limit `sigma_needed` | for any computed solution of the transposed system, the computed multiplier of a column differs from the exact one of the stored basis by at most a bound made of the residual, a lower bound of the smallest singular value, the norm of the column, the rounding of one dot product and the error of the gradient; a sign read beyond the bound is the exact sign; if no exact multiplier lies between minus twice its bound and 0, exactly the negative ones are certified; the norm of the residual `Ax − g` of any computed solution is at most the upward sum of a reading of the computed residual and one of its error bounds `E_dot` | the lower bound of the singular value is a hypothesis, which an estimate of a condition number does not give; without it a sign read beyond the bound can be false (`sigma_needed`, a LOGICAL COUNTERMODEL in exact arithmetic); no overflow; the entries are taken in the stored order, without fused operations; the upper readings are hypotheses, `rhoHi_ge` proves the one of the residual from the others; `residual_ge` asks for a right side of stored numbers and for fewer than `2²⁶` entries in each row, and the upper readings of the two norms are its hypotheses; `residual_prog` has the computed norms in their place; the only instance (`certified_example`) is degenerate; nothing about termination |
| `SlopeBound` | `along_eq`, `slope_split`, `rowHi_ge`, `solve_split`, `slope_err`, `slope_neg`, `step_lowers`, `least_certified`; limit `defect_needed` | the computed sum of the rates of the violated variables and rows differs from the exact slope of their signed sum along the stored direction by at most the rounding of the additions, the rates that are left out, and the residuals of the violated rows in the linear system for the direction; the residual of the solve can be used; a sum below minus this bound shows that the exact slope is negative; a test on computed numbers that shows that a chosen label is the least one with a wrong sign | the list of violated members is fixed and has to be complete, a row whose slack does not move included; costs are `1` or `-1`; the residual is that of the direction that gives the rates; for the statements on the slope no bound of a singular value is needed, and they say nothing about the exact solution of the system or the sign of a multiplier; `least_certified` is about signs of multipliers and has their error bounds as a HYPOTHESIS, and it says nothing if a label before the chosen one is undecided; the step is the exact point on the ray, not the rounded, clamped or snapped one; no overflow; the stored order, without fused operations; without the residuals the conclusion is false (`defect_needed`, a LOGICAL COUNTERMODEL); the instance `slope_example` is degenerate |
| `TermRep` | `step_measure_lt_rep`, `no_infinite_run_rep`, `stutter_bound`; countermodels `no_bar_diverges`, `data_change_diverges`, `stutter_between_only_fails`; examples `line_run`, `lineQP_reaches`, `model_reaches`, `frozen_at_bound_no_run` | no infinite run across basis repairs when a label removed twice may not enter again; without that bar, or when the data change without a repair, there is one | exact arithmetic; finitely many stationary values per epoch (a working set may have a line of stationary points, `line_run`); departures have positive length (`TermZero` adds those of length zero); the three countermodels are about the abstract machine, not a QP; the examples are two small convex QPs |
| `TermZero` | `stepZ_measure_lt`, `no_infinite_runZ`, `reaches_terminalZ`, `stepZ_mu_lt`, `infinite_runZ_deletes`, `infinite_runZ_stalls`, `no_infinite_run_repZ`, `infinite_run_repZ_epoch` | the machine with departures of length zero, which T3 excluded. A THAW of length zero lowers the measure of `TermNd`, so T3 is not needed for it. No run is infinite, also across repairs, if at every state the labels that matter at the point fit next to the working ones (`Need`); without that an infinite run comes to rest at one point and deletes there for ever | exact arithmetic, abstract states; `Need` is a hypothesis here (`TermQp` proves it for a quadratic program with independent active rows); a repair keeps the point; not covered: sides that change inside an epoch, capped steps, a skipped blocker, release moves, resets |
| `TermQp` | `q_lt`, `blocker_indep`, `Good.mem_R`, `Good.done_iff`, `Good.need`, `no_infinite_run_qp`, `no_infinite_run_qp_often`, `move_stepZ`, `delete_stepZ`, `thaw_stepZ` | for a quadratic program Facts A and B are theorems, the steps of the method are steps of the machine, and no run through states of the method (`Good`) is infinite, whatever the choice of the deleted label and of the blocker, if at the points of the run all rows at a side are independent together with the frozen rows | exact arithmetic; the finite mode only: exact ratio test, sides fixed once per epoch, a multiplier threshold of exactly zero, no element test, no skipped blocker, no capped step, no release move and no reset inside the epoch; symmetric `H` of any sign. Independent WORKING rows, which the basis gives, are not enough. A row that starts an epoch beyond its side keeps the widened interval for the whole epoch, and "feasible" refers to it |
| `TermQpReach` | `ratio_test`, `exists_move`, `Good.progress`, `Good.kkt`, `Kkt.global_min`, `Good.kkt_of_no_step`, `qp_reaches`, `enabled_of_licq` | if the objective is bounded below on the feasible set, a state of the method that is not terminal has a step. A terminal state is first-order optimal, and a global minimizer if `H` is positive semidefinite. Some finite run ends there if also the active rows are independent | exact arithmetic; the finite mode only: exact ratio test, sides fixed once per epoch, a multiplier threshold of exactly zero, no element test, no skipped blocker, no capped step, no release move and no reset inside the epoch; "feasible", "first-order" and "global minimizer" refer to the sides of the epoch, that is, to the widened problem if a side was widened; if the interval of an equality row was widened, the machine can delete that row and the method never does, so a state at which the method stops need not be terminal here; `qp_reaches` and `enabled_of_licq` ask that at every feasible point all rows at a side are independent together with the frozen rows; nothing about the curvature at the end; that a direction of the method qualifies is a hypothesis of the step lemmas |
| `TermQpTest` | `nonbasic_independent`, `reduced_test_iff`, `multipliers_eq_redCost`, `method_test_iff_done`, `method_tests`, `line_min_stat` | the reduced gradient from one solve with a nonsingular basis decides stationarity on the face, and at a stationary point its signs decide which label may be thawed or deleted, exactly as the machine defines it | exact arithmetic, all thresholds zero, a nonsingular basis; labels are the variables and the slacks; `method_tests` is about states of the method (`Good`), and that the steps stay in such states is proved for sides fixed for the epoch and an exact ratio test; `method_test_iff_done` does not assume `Good`, but there `done`, in a state in P, means two things: the reduced gradient vanishes on the superbasic labels, and every nonbasic label has at the point a value from its given finite set. The method tests only the first; `Good.mem_R` proves the second for states of the method, and a minimum step can break it (`minimum_step_rhs_outside`); `line_min_stat` takes the effect of inertia control as a hypothesis |
| `TermQpLeast` | `no_infinite_run_least`, `Good.progress_least`, `qp_reaches_least`, `no_infinite_run_rep_least`, `no_infinite_run_rank` | a run through states of the method (`Good`) is finite if from some index on every step that keeps the point deletes only the least label that may be deleted and holds only the least label that blocks; no condition on the active rows; the same across basis repairs (`no_infinite_run_rep_least`). If the objective is also bounded below on the feasible set, this rule is never stuck at a state of the method that is not terminal, and from every state of the method some run that obeys it ends at a first-order point. `no_infinite_run_rank` is about a second rule: at the steps that keep the point the labels of a given set, such as equality rows with a widened interval, are never deleted, and of the others only the least one that may be deleted leaves. Its runs are finite too, and only the counting invariant at the start is asked, not `Good`; that this second rule is never stuck, or that a run under it ends at a first-order point, is not proved | exact arithmetic; the finite mode only: exact ratio test, sides fixed once per epoch, a multiplier threshold of exactly zero, no element test, no skipped blocker, no capped step, no release move and no reset inside the epoch; "first-order" refers to the sides of the epoch, that is, to the widened problem if a side was widened; for `no_infinite_run_rank` nothing is proved about where a run ends; ONE order of the labels for both choices; EVERY label with a nonzero rate takes part, so a preference for large pivots at a tie is outside too; repairs keep the point; the switch from another mode is not modelled |
| `TermQpEpochs` | `TermModel.budget`, `budget_least`, `budget_rank` | a run under a least-label rule is finite also when the epoch changes finitely often. At a change the step is arbitrary, provided the new state satisfies the counting invariant: it may move the point, raise the objective and replace the working labels, the temporaries, the objective, the rows and the sides. All epochs have the same variables and the same labels. `budget_rank` allows each epoch its own label order and its own labels that are never deleted at a step that keeps the point. `TermModel.budget`, without a rule: an infinite run stays from some index on in one epoch and at one point | exact arithmetic; inside an epoch the finite mode only: exact ratio test, sides fixed, a multiplier threshold of exactly zero, no element test, no skipped blocker, no capped step; a release move or a reset has to count as a change of the epoch; from some index on the steps that keep the point obey the rule, for `budget_least` with ONE order of the labels; that some natural number drops at every change of the epoch is a HYPOTHESIS; if only a limit on the iterations supplies it, nothing is gained; nothing about where a run ends |
| `TermQpModels` | countermodels `minimum_step_rhs_outside`, `newton_departure_blocked`, `fan_stuck`, `wheel_cycles`, `dup_active_dependent`, `fan_active_dependent`, `ray_no_step`; instances `corner_reaches`, `corner_run`, `frozen_run`, `wheel_reaches_least` | with a minimum step the right-hand side can leave the finite set of sides and start values; T3 can fail for the direction of the method, and without independent active rows the machine with T3 can be stuck; with free choices a run can cycle for ever on a strictly convex program with three variables and six rows; a nonsingular basis does not make the active rows independent; the hypotheses can be met | exact arithmetic, at most three variables; the cycle uses choices made by hand and is not a run of the least-label rule; `ray_no_step` is a LOGICAL COUNTERMODEL, the others are RULE-LEVEL; not exercised: a label with equal sides, APPEND, a MOVE along a carried direction, a repair, an explicit run of the least-label rule at a tie |
| `TermQpRepeat` | `no_infinite_run_repeat`, `budget_repeat`, `budget_repeat_rank`, `budget_repeat_now`, `budget_count`, `leastRank_last_iff`; countermodel `wheel_short_memory` | the choices are free until the key of a DELETE equals the key of an earlier DELETE made since the point and the epoch last changed. If from this DELETE on, itself included, until the point or the epoch changes, every step that keeps both obeys the least-label rule, the run is finite. The rule is about both choices, the deleted label and the blocker, also at a step that deletes nothing. The key may be any quantity with finitely many values, a hash included. The rule may be switched off again at the next DELETE whose key is new (`budget_repeat_now`), but the keys of all DELETEs have to be kept until the point or the epoch changes: with a memory of five DELETEs a run can cycle for ever. A fixed number of DELETEs at one point is a sufficient sign too, whatever the number (`budget_count`). If the labels that are never deleted come last in the order, the rule that never deletes them is the least-label rule on a step that deletes none of them | exact arithmetic; inside an epoch the finite mode only: exact ratio test, sides fixed, a multiplier threshold of exactly zero, no element test, no skipped blocker, no capped step; `no_infinite_run_repeat` is about one epoch and states of the method (`Good`); the budget forms ask the counting invariant at every index, and that some natural number drops at every change of the epoch is a HYPOTHESIS; `budget_repeat` has ONE order of the labels, `budget_repeat_rank` and `budget_repeat_now` one for each epoch; that a method which keeps more keys, or keeps them longer, is covered is an argument, not a theorem; `wheel_short_memory` is RULE-LEVEL, with choices made by hand; nothing about where a run ends or how long it is |
| `TermQpPhaseOne` | `iteration`, `inf_le`, `phase1_finite`, `no_entry`, `min_of_no_candidate`, `infeasible_of_no_candidate`, `infeasible_of_widened`, `infeasible_of_gap`; countermodels `entry_from_allowance`, `never_priced_not_infeasible`, `tightened_not_infeasible` | with a fixed violated set phase 1 is an epoch of the machine with `H = 0`; pricing a nonbasic label is two of its steps, and the sum of the infeasibilities never rises within an epoch. One stay in phase 1 is finite under the repeat rule, with labels that are never priced, if at every index one of three things happens: a step of the machine in the present epoch; the violated and the superbasic labels together become fewer while a number `c` stays; or `c` drops. A label does not become violated if the allowance of its satisfied side is at most the tolerance with which this side is tested; with a larger one it can, and the sum rises. Without a candidate the sum is minimal among the points that respect the sides of the epoch and in which the working labels that are never priced keep their value. If moreover no label is excluded and no side was tightened, a positive sum means that the original sides have no common point; if one of the two fails, the problem can be feasible | exact arithmetic; the scope of `TermQpRepeat`, with the rule for the deleted label and for the blocker; that the number `c` exists is a HYPOTHESIS: it has to drop at repairs, at resets, and at every step at which a label becomes violated; if only a limit on the iterations supplies it, nothing is gained; one stay only, not the number of stays; the countermodels are RULE-LEVEL, with one variable, and how a run gets to their starts is not shown; nothing about the number of steps, about a tolerance for the reduced costs at the end, or about a verdict of the code |
| `TermQpFront` | `budget_repeat_rank_iter`, `phase1_finite_iter`, `moveFront`, `FrontRule`, `FrontRule.finite`, `FrontRule.finite_phase1`, `moveFront_last` | the finiteness results of `TermQpRepeat` and `TermQpPhaseOne` with an order of the labels for each index of the run: it has to stay the same only within a stall, and may change at any other time, also inside an epoch. This covers the rule that moves a set of labels to the front of the order when a stall begins, the choice that begins the stall included. The set is arbitrary, so labels that were put at the end earlier may be moved or not; labels that come last and are not moved still come last. The stalls of a method may be longer than those of the repeat rule | exact arithmetic; the scope of the two modules: inside an epoch sides fixed, exact ratio test, every label with a nonzero rate takes part, no skipped blocker, no capped step; the rule is about the deleted label and the blocker; that the budget, in phase 1 the number `c`, exists is a HYPOTHESIS; no statement about the number of steps, so nothing here shows that the move helps; no example shows that the order has to stay the same within a stall; nothing about where a run ends |
| `ResetModel` | `reentry_bound`, `bound_attained`, `bound_fails_without_raise` | at most `2 + √(M/5)` re-entries to phase 1 in `M` minor iterations; this fails if a re-entry does not lengthen the sequence | counters only |
| `Phase1Labels` | `superbasic_count`, `solves_le`, `tried_once`, `next_pass_differs`, `pass_separated`, `cut_short_by_restart`, `part_path`, `basis_path` | the number of superbasics does not rise at a step; at most `nx` direction solves between two restarts of a pass; a variable with equal bounds never becomes superbasic, if the partition rule holds at the start | label moves of phase 1 only; which variables have equal bounds is given; termination of phase 1 is not claimed |
| `EntryLabels` | `bs_reduced_extends`, `entry_part`, `entry_then_phase1`, `entry_then_phase1_sides`, `exit_relabel`, `one_sided_escapes`, `shortfall_frees_row`, `reduced_choice_ignores_coupling` | if the basic and superbasic columns have full row rank, every nonsingular choice on the reduced matrix gives a nonsingular basis with the kept slacks; from arbitrary inherited labels the partition rule holds, and every nonbasic variable is at a finite side, after the entry and through phase 1; so a variable without a finite side is never nonbasic, and making it superbasic is not a removal; if a solve ends inside an exchange, the old labels with the entering variable made superbasic satisfy the same rules; a good choice on the reduced rows can be badly conditioned on all rows | which sides are finite is given, for one box in the entry and in phase 1; that both sides of a variable or row with equal bounds are finite is a hypothesis; the entry check of the kernel has to guarantee it; that a phase-1 step ends at a finite side is a hypothesis too; values are not modelled; the matrix part and the label part are not linked by a theorem; no bound on conditioning |
| `RebasisStart` | `outcome_part`, `outcome_cert`, `attempts_est`, `unchanged_fires_iff`, `grown_fires`, `rejections_le_scaled`, `start_work_one`; limits `plain_loses`, `alternating_fires_iff`, `estimate_too_large` | after an accepted or a rejected re-basis attempt at the start of a solve the partition rule, the finite sides, the basis size and a certified bound stand; an attempt is rejected if the new basis needs a repair, cannot be factorized, has too many superbasics or lowers the estimate below `f` times the old one; one attempt leaves at least `f` times the estimate, `k` attempts in a row at least `f ^ k` times; with an unchanged condition reading and no repair the trigger fires at every 23rd warm start; at most 46 factorizations at a start with one attempt, failed ones included, 45 if it is accepted | a stated limit: several accepted attempts can together lower the estimate by the factor `f ^ k`, and the comparison does not prevent it; estimates are real numbers and nothing is claimed about singular values: an estimate can be far too large; that a rejection restores the state is the rule itself, and that the restored basis can be factorized again is assumed; the labels of a candidate are assumed to be a reduced re-basis, and a certified bound to follow the refresh rule; at most one attempt per start, and limits on the reading, are hypotheses; repairs are not counted, and a repair that writes the condition record is not modelled; no bound on the number of attempts over many solves |
| `PricingRestart` | `restarts_le`, `restarts_attained`, `segment_solves_le`, `pass_solves_le`, `result_from_standing` | at most 21 restarts in one pass, and the model allows 21; at most `n` direction solves between two restarts, `n` the size of a set that contains every candidate; at most `22·nx` in the whole pass, `nx` the number of labels that are not basic; the result rests on the factors that stand at the end | what makes a solve fail is a free choice; solves repeated inside a reaction to test new factors are not counted; the link to the label model in `Phase1Labels` is in `PricingLink` |
| `PricingLink` | `run_iff_trace`, `trace_path`, `tried_image`, `trace_counts`, `passes_work`, `passes_between`, `entry_passes_work`; limits `path_without_run`, `endNone_without_run`, `kept_set_no_refactor` | every run of the model of a pass (`PricingRestart`) in which a restart empties the ineligible set, as the rule says, is mapped, event by event, to a path of the label model (`Phase1Labels`), with the same tries in the same order, except those whose solve failed, and the same restarts on new factors, also when the pass is cut by a repair or an error; over a sequence of passes joined by label events, from arbitrary inherited labels too, the partition rule, the finite sides and the size of the basis are kept, and at most `22·nx·(c + 1)` direction solves are made, failed ones included, `c` the number of steps, abandoned exchanges, repairs, discarded answers, re-evaluations and resets | one direction only: the label model has paths that are no run; a restart that keeps the ineligible set is no `refactor` event of the label model; the number `c` is not bounded here, so neither is the work of phase 1; candidates are unpinned and nonbasic or superbasic; both sides of a variable or row with equal bounds are finite, and every step ends at a finite side; one stay in phase 1; not counted: multiplier solves, refinement, solves repeated inside a reaction; the order of the candidates and what makes a solve fail are free; that a pass starts on the factors the one before it left is not modelled |
| `PriceScale` | `mult_rows`, `score_rows`, `score_rows_phase1`, `score_rows_phase2`, `score_column`, `price_column`, `same_best`; limit `violated_needed` | added and REVIEWED 2026-12-22 (the record is above). Candidates are ordered by the size of the reduced cost over the 2-norm of the stored column (1 for a slack). A common factor `r` of all rows leaves every phase-1 score unchanged, if no structural variable is outside its box, and divides every phase-2 score by `r`; the unit of one variable leaves every score unchanged, in phase 1 if that variable is inside its box. Without the first condition the order can change | exact arithmetic, a nonsingular basis, no empty structural column among those scaled, a given set of candidates; nothing about the ratio test, tolerances or the number of iterations; no code is claimed to use this order |
| `DriftModel` | `protocol_bound`, `protocol_progress`, `protocol_status`, `unfixable_once`, `quiescent_only`, `exit_rerun_bound`, `answer_not_stale`, `phase_one_residual` | work of one drift protocol run (at most 23 factorizations, 22 without a remake); checks run only at quiescent points; an exit answer is acted on only after its tests were evaluated at the current point and with the standing factors | drift is a function of the point and the working data (a deterministic row pass in the code); that one evaluation of the exit tests uses the standing factors is part of the rules |

[CHANGED 2026-12-21] `RepairRule.remove_ne` (group 10d) asks for a nonempty removal set only when the basis is NOT
accepted; the earlier form was false of the rule. `run_sound` states the all-slack certificate for a matrix of
any size. Runs that end in a status are outside the structure.

### Group 18 (a first-order certificate for the l1 constraint violation) — REVIEWED 2026-12-21 (independent statement review @ `c10218270`; the `RestoRadius` rows @ `25207d6e9`, those on a changed Jacobian and the rounded test @ `e0907b7ab`; the `RestoCurvature` row @ `946cccb54`; the `RestoReach` row @ `092a9bc3c`)

*(2026-12-21)* What the multipliers of an l1 feasibility restoration certify when it stops at a point `x` that
violates the constraints. A certified point is "locally infeasible" in this sense: no step within the bounds and
the radii `D_j` reduces the linearised constraint violation by more than the fraction `G`, on the solver's scaled
rows. Without convexity this does not show that the problem is infeasible, nor that `x` is a local minimiser of
the violation: `first_order_limit` has `G = 0` at a maximum of the violation, while another point satisfies the
row. "Reviewed" means that the statements and docstrings say what is intended, within the scope given here. No C++
procedure is covered by this group.

Exact real arithmetic. The multipliers are free parameters: any values within the stated limits give a valid
bound, whether or not the restoration has converged. The rows and the box are the ones the solver works with: an
inequality row enters with its value without the slack, and the bounds are the relaxed ones. Not modelled:
rounding, except for what the rows on the rounded test and on `RestoReach` below assume; the choice of the threshold for `G` and, in
`RestoCertificate`, of the radii; the solver's own residuals and stopping test; the proximal-switch mode of the
restoration.

*(2026-12-21)* `RestoRadius` is about one candidate rule that needs row multipliers only and chooses the radii
`D_j` itself. The thresholds of its ladder are a parameter of the statements. The examples show what the radii
`θ / κ_j`, the ladder and the entries at other points are for, not that they are sufficient; an accepted point
can have a feasible point far away, also in the convex case (`parallel_rows_accepted`).

| Part | Main results | What it says | Scope and hypotheses |
|---|---|---|---|
| linearised violation | `linViol_ge_core`, `linViol_ge_lower`, `linViol_ge_of_test`, `linViol_ge_ratio`, `ratio_nonneg` | a lower bound on the l1 violation of the linearised rows after any step that ends in the box: without a radius, within radii, as a test without division, and as the fraction `1 − G` of a positive violation at `x` | equality multipliers in `[-1, 1]`, inequality multipliers in `[0, 1]`, bound multipliers not negative and zero on infinite sides; rows `c_I ≤ 0`. The end of the step lies in the box; `x` itself, and radii that are not negative, only for `ratio_nonneg` |
| scaled rows | `linViol_scale`, `weighted_ge_lower`, `weighted_ge_of_test`, `weighted_ge_ratio` | a certificate for the rows `s_i c_i` bounds the violation weighted by the `s_i` | factors not negative; the unweighted violation is not certified (`unweighted_countermodel`) |
| convex rows | `tangent_le_of_convexOn`, `ConvexRows.firstOrder`, `nonlinear_ge_ratio`, `nonlinear_ge_ratio_dilated`, `not_feasible_within`, `not_feasible_of_dist_lt`, `not_feasible_in_box` | the same bounds for the nonlinear weighted violation; `G < 1` excludes feasible points of the box within the radii, at sup-norm distance less than `D / G`, or in the whole box | affine equality rows, inequality rows convex on a set that contains `x` and the points in question, true values and Jacobians at `x`, a positive weighted violation at `x`. The forms beyond the radii (`nonlinear_ge_ratio_dilated`, and `D / G` with a scalar radius `D > 0`) need `x` in the box; the form for the whole box needs, for each column, a zero residual or a radius that covers its interval |
| limits and countermodels | `first_order_limit`, `small_ratio_slope`, `unweighted_countermodel`; `orientation_countermodel`, `infinite_side_countermodel`, `slack_countermodel` | `G = 0` can hold at a maximum of the violation; a small `G` does not limit the slope; the violation of the unscaled rows is not certified; the bound is false for rows read as `c_I ≥ 0`, for a nonzero multiplier on an infinite side, and for the slack-completed value `g + s` in place of `g` | statements about the certificate and its hypotheses, not about a run of the solver |
| instances | `example_valid`, `example_attained`, `outside_convexRows`, `outside_valid`, `outside_not_feasible`, `convexRow_not_feasible` | the hypotheses can be met with `0 < G < 1` and both kinds of rows, also with `x` outside the box and with row factors; the bound is attained | small examples; the solver only scales rows down, so it does not produce the factor `2` of the `outside_*` instance; `convexRow_not_feasible` is degenerate (no equality row, no bound) |
| `RestoRadius`: closed form | `linViol_ge_lowerC`, `neg_travel_le`, `lowerC_attained`, `lower_le_lowerC` | `yᵀc − Σ_j abs t_j * min(D_j, room_j)` with `t = Jᵀy` bounds the linearised violation from below after every step that ends in the box and stays within the radii; it is the minimum of `yᵀc + tᵀd` over these steps, and no bound multipliers improve it | valid row multipliers; the last two need `x` in the box and `D ≥ 0` |
| `RestoRadius`: the rule | `Verdict.passes`, `passes_of_zeroed`, `Accepts.linViol_ge_dilated`, `Accepts.not_feasible`, `Passes.linViol_ge`, `slope_eq_zero_of_kappa_eq_zero` | radii `D_j = max X (θ / κ_j)`, `κ_j = Σ_i abs y_i * B_ij`; the test may be tried with several multipliers, and one that passes excludes, among the steps that end in the box and stay within `t` times its radii, `t ≥ 1`, those that bring the linearised violation below `(1 − t ε) θ`; for `t ε < 1` no feasible point of the box there | valid row multipliers; `B ≥ abs J` at `x`; `B`, `X` and `ε` are given numbers; `x` in the box; `not_feasible` only for affine equality rows and convex inequality rows. That the rule chooses good radii is not proved |
| `RestoRadius`: meaning of acceptance | `Accepts.column`, `slope_le_iff_exists_jac`, `Passes.backward_error` | in every column `abs t_j ≤ ε κ_j` or `abs t_j * room_j ≤ ε θ`; for some Jacobian within `ε B` no step in the box, whatever its length, brings the linearised violation below `(1 − ε) θ` | `B ≥ abs J` at `x`, `x` in the box; a statement about a nearby Jacobian, not about the given one |
| `RestoRadius`: a changed Jacobian | `Accepts.linViol_ge_of_jac`, `Accepts.linViol_pos_of_jac` | for the same row values and any Jacobian within `δ B` of the given one, the lower bound `(1 − ε) θ` falls by at most `δ Σ_j κ_j * abs d_j`, for a step `d` that ends in the box and stays within the exact radii `D_j = max X (θ / κ_j)`; if `δ Σ_j κ_j D_j < (1 − ε) θ`, the sum over the columns with `κ_j > 0`, no step that ends in the box and has `abs d_j ≤ D_j` in these columns solves the changed linearised rows | one accepted valid multiplier, whose radii are meant; for the second theorem also `δ ≥ 0` and `B ≥ abs J` at `x`; nothing about steps beyond the radii |
| `RestoRadius`: the rounded test | `Accepts.of_rounded`, `RoundedTest.Sound.accepts`, `RoundedTest.Sound.linViol_ge`; `rounded_example`, `radius_down_countermodel` | a pass of the test with outward rounded numbers is a pass of the exact test, so the statements about `Accepts` hold with the EXACT radii `max X (θ / κ_j)`; for the STORED radii, which are not smaller and may be infinite, `RoundedTest.Sound.linViol_ge`: no step that ends in the box and stays within them brings the linearised violation below `(1 − ε) θ`. The obligations can be met; with a radius below the exact one the comparison can pass while the exact test fails | the inequalities listed in `RoundedTest.Bounds` (`Accepts.of_rounded`) or, step by step, in `RoundedTest.Sound` (the other two), which contain `x` in the box and that a number that is not zero is not treated as zero; all numbers finite except radii, distances to the bounds and their minimum, and this minimum finite in every column that is not skipped; the claim for the stored radii needs a valid multiplier, and the statements about `Accepts` keep their own hypotheses. That code computes such numbers is not proved; the rows and the Jacobian are taken as stored |
| `RestoReach` | `Reach.linViol_ge`, `Reach.linViol_ge_box`, `Reach.linViol_ge_dilated`, `Reach.far`, `Accepts.reach`, `Reach.of_rounded`, `Reach.of_rounded_top`; limit `far_attained` | one distance `R`: no step that ends in the box and changes no variable by more than `R` brings the linearised violation below `(1 − ε) θ`; within `s R`, `s ≥ 1`, it stays at least `(1 − s ε) θ`; a step in the box that solves the linearised rows changes some variable by at least `R / ε`, and equality occurs; a pass gives the reference size `X` as such a distance; the form computed in one pass with outward rounded numbers is one, and if every used column has a finite distance to its bound and all charges fit, there is no limit on the step but the box | valid row multipliers; `x` in the box for the second and third statement, for the third also `θ > 0` and `0 < ε < 1`; positive size factors; one `X` for all columns; `R` is not claimed to be the largest such distance; nothing about the nonlinear rows; the rounded numbers enter through inequalities, overflow is not modelled |
| `RestoRadius`: what motivates the rule | `scalar_radius_too_short`, `largest_entry_too_short`, `violated_rows_too_short`; `small_multiplier`, `square_row`, `satisfied_row_needed` | shorter radii accept a point with a feasible point far away, and the rule rejects it; a small multiplier, a radius from the entries at `x` alone, or `0` on a satisfied inequality row can make the test fail on rows that have no solution | small examples about the rule, not about a run of the solver |
| `RestoRadius`: limits and instances | `cap_row_accepted`; `parallel_rows_accepted`, `other_point_accepted`; `slopeRows_accepted`; `outside_countermodel`; `rule_example` | the rule accepts a nonconvex row with a feasible point within the radius, and affine or convex rows with a feasible point far away; it does not limit the slope of the violation; the comparison with bound multipliers needs `x` in the box; one accepted instance with three kinds of columns | small examples about the rule, not about a run of the solver |
| `RestoCurvature` | `viol_ge_of_cost`, `loss_le_curvCost`, `viol_ge_curvLower`, `curvCost_isGreatest`, `loss_le_free`, `neg_curvature_cost`, `posSemidef_of_sub_diagonal`, `posSemidef_sub_diagonal`, `quadratic_rows`; `square_accepted`, `line_refused`, `cap_not_covered` | a bound for a possible later check, not part of the rule above: with `H − diag m` positive semidefinite (`m = 0` only if `H` is), the violation after a step is at least `yᵀc` minus one cost per column, minus a remainder bound, for every step whose loss `−(t_j d_j + m_j d_j² / 2)` in each column is at most the cost of that column; the cost for `m_j ≥ 0` in closed form, for steps that end in the box and stay within the radii, and for `m_j > 0` also for steps of any length; for `m_j ≤ 0` from both ends of the interval that contains `d_j`; a Hessian that is not positive semidefinite admits no `m ≥ 0`. Of the three examples one is accepted; in the other two no valid multiplier and no admissible `m` give a positive bound over all steps up to a given length | valid row multipliers; `x` and the end of the step in the box, `D ≥ 0` (for `loss_le_curvCost` and `viol_ge_curvLower`); `H` symmetric for `posSemidef_sub_diagonal`; `H` is the Hessian of the rows alone; remainder zero for quadratic rows, a hypothesis otherwise; the choice of `m` and of the radii is not justified by a theorem. No solver procedure uses this bound yet |

### Group 19 (the dual test, the ledger of releases, the search for a way down)

*(2026-12-30)* Rules of the active-set kernel, code @ `550bcbccf`. Status: statements read three times by independent readers
on 2026-12-30, repaired after each reading; contract sheets are missing.
Exact numbers unless a docstring says otherwise; each file lists its gaps in its header.

| File | Lean names | What is proved | Limits |
|---|---|---|---|
| `DualLimits` | `backward_error`, `backward_minimizer`, `objective_bound`; `end_test_exact`, `cap_gives_caller`; `takes_column`, `takes_with_dropped`, `takes_superbasic`, `some_row`, `dropped_rows`; limits `own_cost_hides`, `eight_is_not_enough` | a point that passes satisfies the first-order conditions exactly for costs changed by at most `L j` and row sides changed by at most `ell i`; the computed test counts its error against the point; how large the rounding bound may be so that what the loop leaves passes at the end | RULE-LEVEL `own_cost_hides`: a large given cost hides an error of order 1 in its own column. For the SQP main subproblem and optimal-end check, `cap_gives_caller` bounds an error within ten times the returned cap by `t` in both solver and caller units, provided the cap is at most `t * min(1, obj * col) / 10`. The smallest-normal floor in `price_cap` can violate that premise. Second-order corrections, the rungs of the elastic ladder and a problem that is given to the kernel by itself have no cap. RULE-LEVEL `eight_is_not_enough`: for `0 < t ≤ 1/80`, the model with dropped rows can leave a label that the end refuses |
| `ReleaseLedger` | `releases_le`, `no_infinite_run`, `lower_values`, `run_exists`; limit `renewing_loops` | the number of releases of one solve is finite, whatever the order of the choices | far too large to say anything about time; a full ledger refuses nothing, and then the iteration limit ends the solve |
| `DescentSearch` | `fall_of_step`, `own_way_bound`, `none_found`, `singles_complete`, `kept_end`; limits `upper_end_is_wrong`, `rate_is_needed`, `singles_miss`, `optimal_can_be_higher` | the step promises a fall; if a label has no way down, then along every feasible step of its direction the curvature takes away at most the limit for each unit that the label moves, and what the slope takes away within its tolerance comes on top; the end that is returned is not above the first one that was left, unless it stands of itself | RULE-LEVEL `singles_miss`: "none found" is no proof of a minimizer, two labels together can have a way down. RULE-LEVEL `optimal_can_be_higher`: the value of an end that stands of itself is not compared |

Audit: 48 new entries at the end of `qp-kernel-axioms.txt`; axioms at most `propext`, `Classical.choice`,
`Quot.sound`.

### Group 11 (T6(b), code `ExactAccumulator` and `farkas_exact_exceeds`) — proved (statement reviewed @ `9b02b23b6`)

Formalized against `8b9280332` (`exact_sum.{h,cpp}`, `walk_engine.cpp`).
Integer arithmetic on `ℕ`/`ℤ`, with every C++ integer operation shown to stay inside its type
(`uint32_t`, `uint64_t`, `int64_t`, array bounds), so the unbounded semantics is the machine's.

| Lean name | Code | Verdict | Notes |
|---|---|---|---|
| `decode_val`, `decode_bounds`, `decode_none_iff`, `decode_m_eq_zero_iff`, `decode_negZero` | `ES.cpp:101-117` | proved | decoded `±m·2^e` = IEEE value; `m < 2⁵³`, `−1074 ≤ e ≤ 971`; inf/NaN refused; `±0` give `m = 0` |
| `carry_spec`, `mulDigits_spec`, `prodDigits_spec` | `ES.cpp:118-142, 163-181` | proved | exact base-2³² multiplication, no `uint64_t` wrap, no write outside `out[0..8)`; needs `≤ 3` factors (`n32 ≤ 6` before a multiply) |
| `shift_spec`, `shift_no_wrap`, `place_index_le` | `ES.cpp:185-204` | proved | `s = e + 3232 ∈ [10, 6145]` (C++ `/`, `%` on `s ≥ 0` are floor), nonzero digits at index `≤ 196` |
| `step_safe`, `step_val`, `forLoop_spec`, `normalize_spec` | `ES.cpp:210-231` | proved | `int64_t`-safe and value-preserving given digits `≤ 2⁶² + 2³²` below the top and `|d_203| ≤ 2⁶² + 1`; result in normal form; the while loop runs at most once |
| `addD_val`, `inv_add`, `inv_normalize`, `Inv`, `Pre` | `ES.cpp:155-208` | proved | invariant under `add_product` with normalization every `2³⁰` products; needs `≤ 2²⁵⁴` products in total |
| `top_digit_bound`, `top_digit_safe` | `ES.h:86` | proved | `|d_203| < N·2⁻¹⁹² + 1`: the lander's "unreachable below ~2²⁵⁵" is right; the header's "below 2⁶⁰ terms" is far more conservative than needed |
| `scan_sign`, `sign_exact`, `run_sign`, `accSign_exact` | `ES.cpp:233-247` | proved | `sign()` = sign of the exact real sum of the products, for any run of `≤ 2²⁵⁴` valid calls (`1..3` finite factors) |
| `exceeds_iff` | `WE.cpp:77-121` `farkas_exact_exceeds` | proved | for finite inputs: `true` iff every column with exact `w_i ≠ 0` has its needed side usable (`|c| < infinite_bound`) and the exact `S − T > 0`, `S = Σ_{w_i≠0} w_i c_i − y_Eᵀb_E − y_Iᵀb_I`, `T` the threshold double entered as the negated one-factor product; sparse walk modelled dense (equal for finite inputs) |
| `certifies_infeasible`, `certifies_infeasible_tol` | `WE.cpp:6929-7084` `farkas_certifies` (its exact last step) | proved | with `y_I ≥ 0` (the clipped `y`) and `T ≥ 0`: no `x` with `A_E x = b_E`, `A_I x ≤ b_I` in the box (only usable sides constrain `x`, so every point of the QP's box qualifies), through `theoremF_i`; the TOLERANCE form (rows within `ρ`) needs the extra hypothesis `T ≥ Σ|y_E|ρ_E + Σ y_I ρ_I`, which the code's rounded `10·margin` is not proved to satisfy |
| `certifies_no_accepted`, `certifies_no_accepted_weighted`, `rowLim_hull`; instance `margin_example` (`MarginBox`) | none; a rule for a later kernel | proved; added and REVIEWED 2026-12-22 (see its record) | a row test at `x` with the limit `t + g (Σ_j abs a_j * abs x_j + abs b) + u`: if the threshold is at least the weighted sum of these limits with bounds `X_j` in the place of `abs x_j`, a `true` of the exact test excludes every point of the box that passes the row test. `X_j` is needed only where a row of nonzero weight has an entry; without a finite bound there the statement does not apply. Limits, row sums and the weighted sum are exact numbers: that a program rounds them in the safe direction is not proved. It says nothing about the shipped `10·margin`. In the weighted form nothing is assumed of a row of weight 0 except that its numbers are finite |
| `row_bound`, `row_bound_neg`, `block_bound`, `steps_keep`, `derived_excludes_weighted`; `derived_excludes`, `derived_excludes_tol` (`DerivedBox`) | none; a rule for a later kernel | proved; added and REVIEWED 2026-12-22 (see its record) | sides derived from the rows hold for every point that passes the row test, although its limit grows with the variable that is bounded. If the derived box keeps every accepted point of the first box (a hypothesis), a `true` of the exact test over it excludes every point of the first box that is accepted by the rows of nonzero weight and by the rows that were read. `derived_excludes` and `derived_excludes_tol` assume the acceptance of every row of the input, those of weight 0 included. Exact numbers: that a program rounds the sides outwards is not proved |
| `term_le`, `quot_le`, `row_side`, `block_row`, `derived_excludes_of`, `derived_excludes_tol_of`, `derived_excludes_tol_weighted`; instance `derived_example` (`DerivedSteps`) | none; a rule for a later kernel | proved; added and REVIEWED 2026-12-22 (see its record) | the steps from finite sides and a quotient to `row_bound`, and from a row with two sides to `block_bound`; the certificate for any acceptance that includes the weighted rows; the one for a threshold that covers the tolerance only, with nothing assumed of the other rows. The instance has a side derived from a row of weight 0, and a logical countermodel: the acceptance of the weighted rows alone is not enough |

### Group 12 (round-5 proof obligations, the selected picks) — proved (statement reviewed @ `9b02b23b6`)

| Lean name | Obligation | Verdict | Notes |
|---|---|---|---|
| `rank_need_counterexample_vacuous`, `rank_need_counterexample` | PO-RANK-NEED (i), T-R2 r5 §1.2 | proved: with `rank(A_P) < |P|`, `ZᵀHZ ≻ 0` on admissible `Z` does not give `H ≻ 0` on `null(A_P)` | two variables (vacuous `Z`) and three variables (one null vector with positive curvature) |
| `rank_need_perturbation`, `frob_mul_le` | PO-RANK-NEED (ii) | proved, Frobenius norm | the `σ_min(A_P) ≥ σ_lo > 0` hypothesis is NOT needed for the inequality (it is what bounds `e`) |

## Not modelled

- **Executable readings → exact premises.** The terminal-outcome theorems (groups 5–8) assume exact
  KKT and exact curvature premises. The links from the executable readings — floating-point
  readings, COP-FP, the PD certificate, stored-step feasibility and decrease — to those premises are
  NOT formalized, except the floating-point pieces proved against the code or an approved
  transcription: the outward primitives, the BK kernels, `column_norms`, S-FP, R-FP and G-FP
  (groups 9–10a), the dropped-η mutants (13a), FROB-TRACK-FP, r1, PO-1(b), BAND, WEYL, COP test S
  and B-FP (14b–14i), Claim AX, the line-model bounds, CERT/D-FP and the computed step-rule inputs
  (15a–15d), and the conditional schemas for CONG-FP and PO-L2a (14k, 16a–16c). None of these
  composes into a proof that an executable reading discharges a terminal theorem's exact premise.

- (Updated 2026-12-18; groups 9–16 model the floating-point layer.) IEEE binary64 itself: the
  floating-point theorems hold in the abstract `FPModel`/`FPModelR`, whose fields (outward rounding
  and Claim OUT, the absolute underflow terms, the rounding laws) are assumptions, not derived from
  IEEE 754. One inhabitant of `FPModelR`, `GridModel.gridModel` (`TwoSum.lean`), has as its
  representable numbers exactly the `m·2^e` with integers `|m| < 2⁵³` and `e ≥ −1074`: the finite
  binary64 numbers with the upper limit on the exponent removed, so nothing overflows in it. Its
  rounding is to a nearest such number, with ties broken in an unspecified symmetric way, and its
  `succ` is an upper bound of the next grid number, not that number. The no-overflow premise is not a
  Lean theorem (no theorem takes a no-overflow argument); overflow is modelled only in the descent
  test (group 15c), where the overflow rule is a definition (`rndX`). The overflow paths of S-FP are argued only. SCALE's
  exactness (T16) is proved for one guarded power-of-two multiplication (13c), not for the code.
- The implementation's refinement of the active-set machine. From QP data, in exact arithmetic and for the
  finite mode only (exact ratio test, sides fixed once per epoch), group 17 proves Facts A and B, the meaning
  of the tests, the existence of steps if the objective is bounded below, and finite runs under independent
  active rows or a least-label rule; T3 is not proved and can fail. Outside it: expanding tolerances, minimum
  steps, shifts that arise during an epoch, a multiplier threshold above zero, an element test in the ratio
  test, a skipped blocker, capped steps, release moves, resets inside an epoch, a proof that the epoch changes
  only finitely often, the switch between the modes, inertia control; the executable
  REPAIR rule (group 10d's acceptance and removal rules are abstract, the re-entry pass is not
  modelled).
- No C++ rF or CONG module is proved: groups 14k and 16 gate code not yet written. The descent module
  exists (`descent_certificate.cpp` @ `8eb564cb5`); group 15 is proved about its formulas, compared by
  reading, not about the C++ itself.
- §11 T6(b) beyond group 11: V0 validation (`kInvalidInput`), the `< 2³¹` dimension limits, the
  rounded filter of `farkas_certifies` (it only ever rejects), and the floating-point computation of
  `margin`. (The design's 68/104-limb accumulators are superseded by the shipped 204-digit
  `ExactAccumulator`, which group 11 proves.)
- The stored step in code: AXPY, clamping and snaps, Claim AX, `CERT`, Theorem D-FP and the bounds
  `γ_hi`, `κ_hi`, `κ_lo` are proved only against the approved transcription of design §5.5
  (groups 15a–15d, `kappaLo_sound` included); the groups 1–4 step-rule results concern the ideal
  point `x + αd` with `γ_hi`, `κ_hi` as hypotheses. The shipped `LineMinimizer` label is not linked
  to these theorems.
- The concrete TQ/Cholesky representation and its updates; REP is abstract (`R ≤ N`, positive definite
  on `R`, `dim N ≤ dim R + 1`).
- GMSW Lemma 4.5 and the intermediate-iterate sequence it is stated over (Gill, Murray, Saunders &
  Wright, SIAM Review 33, 1991, §4). The first-order half of the deletion guard (GMSW §2.4) is now
  modelled in `InertiaStationarity.lean`, still over the abstract REP.
- §11 T7 and T9–T16 (apart from incidental exact lemmas and the floating-point pieces above).

## Build and axiom audit

From `proofs/lean`:

```
lake build QpKernelProofs
lake env lean QpKernelAxioms.lean
```

The audit output is recorded in `qp-kernel-axioms.txt`. Every audited theorem depends only on
`propext`, `Classical.choice` and `Quot.sound`, the same three axioms the other Lean libraries here
admit. The tree has no `sorry`, no `admit` and no new axioms. When a theorem is added or renamed,
extend `QpKernelAxioms.lean` and regenerate the recorded output.
