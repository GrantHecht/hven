# Globalization formalization — proposal menu (v0.2.1 "globalization soundness")

**Status: SURVEY ONLY — no proofs in this document.** This is the proposal menu
for the hven globalization formalization line targeted at release 0.2.1. Each
entry names a globalization design decision that is either (a) a departure from
the published method it derives from or (b) in-house, and gives: the deciding
code, the published theorem it should inherit, which hypothesis the code does
or does not meet, the abstract statement worth formalizing in Lean, a rough
effort estimate, formalizability status, and a disposition recommendation.

- **Surveyed at:** `origin/m8-api-round` @ `f651ed1f8` (this branch's base);
  every `file:line` below was re-verified in this tree by this pass unless
  marked otherwise.
- **Inputs:** the design-departures audit (branch `mac/design-departures-audit`
  @ `5aa344c2e`): `docs/notes/2026-12-design-departures-sqp.md` ("sqp-rep";
  its Appendix B queue cited as **[sqp-rep F1..F11]**),
  `docs/notes/2026-12-design-departures-ipm.md` ("ipm-rep"; its Appendix C
  queue cited as **[ipm C.1..C.11]**, entries by number),
  `docs/notes/2026-12-selectable-strategies-audit.md` ("strat-audit"; findings
  **[strat F1..F12]**, formalization queue **[strat Q1..Q12]**).
- **Prior Lean work:** branch `lean-filter-linesearch` @ `95b796503`
  (`proofs/lean/GlobalizationProofs/`, 104 audited theorems, no sorry, axioms
  `propext`/`Classical.choice`/`Quot.sound` only), with the independent
  statement-faithfulness review of 2026-12-12. "PROVED" below means proved
  there; the review's two standing blockers (the SQP `ReductionResume`
  relation compares against the rejected trial, not the requesting iterate;
  infinite resumes unreachable under `max_restoration_entries = 10`) are
  carried where they apply. Known review qualification carried throughout:
  the existing Lean line-search model is LINEAR in α, while the SQP engine's
  `pred_df` is KLV's quadratic model (6b) verbatim — the gap is the Lean
  model's, not hven's.

## 0. Framing — the maintainer's rules (binding on this menu)

1. **Every in-house, non-published, formalizable design decision gets
   formalized.** Faithful published-method implementations carry model↔code
   assumptions only.
2. **The filter and funnel acceptance strategies must EACH be optimal against
   their OWN theory** — the filter against Wächter–Biegler 2005, the funnel
   against Kiessling–Leyffer–Vanaret — with per-strategy repairs allowed.
   Entries below therefore never judge one strategy by the other's theorem,
   and repairs that differ per strategy (notably the α_min forms, which are
   PROVED to have to differ: `alphaMin_pos` vs `funnelAlphaMin_nonpos_inside`)
   are first-class, not a defect.
3. Experimental ships only labeled; promotion/removal fields live in the
   strategies audit's register, not here. This menu only assigns each entry a
   theory-alignment disposition.

## 0.1 Conventions

**Citations.** Papers marked **[held]** are present in the papers store, a working copy outside the
repository, and the named theorem numbers were verified against the PDF (by this
pass or by the audits' verbatim reads); papers marked
**[not verified against the paper — not held locally]** are cited from the
audits' or from recollection and listed in §14. Key held papers:

- **KLV26** — Kiessling, Leyffer, Vanaret, "A unified funnel restoration SQP
  algorithm", Math. Program. B 217:323–367 (2026) [held; Theorem 1, Theorem 2,
  Lemmas 4/5, Remark 1 spot-verified in the journal PDF by this pass].
  Equation numbers (5)–(17) and Algorithms 2–5 below follow the arXiv
  2409.09208v1 numbering the audits read verbatim; re-verify eq numbering
  against the journal copy before proofs cite it.
- **WB05** — Wächter & Biegler, SIAM J. Optim. 16(1):1–31 (2005) [held;
  Algorithm I, Lemmas 1–11, Theorems 1–3, Assumptions G/B verified by the
  IPM audit's full read; Algorithm I / Lemma 5 / Assumptions G spot-verified
  by this pass].
- **WB06** — Wächter & Biegler, Math. Program. 106:25–57 (2006) [held].
- **FL02** — Fletcher & Leyffer, Math. Program. 91:239–269 (2002) [held].
- **FLT02** — Fletcher, Leyffer, Toint, SIOPT 13(1) (2002) [held; Lemma 5 and
  Theorem 7 spot-verified by this pass].
- **GT** — Gould & Toint, "Nonlinear programming without a penalty function
  or a filter", Math. Program. 122:155–196 (2010) [held as the 2010 paper;
  the IPM audit read RAL-TR-2007-016 — Alg. 2.1, eqs (2.39)/(2.41)].
- **WMNO06** — Waltz, Morales, Nocedal, Orban, Math. Program. 107:391–408
  (2006) [held; §3.3 (3.13), §3.4 (3.14)].
- **NA181** — Fletcher–Leyffer filterSQP manual [held]. **SNOPT** — GMS05
  SIAM Review 47(1) + User's Guide [held, papers only; the SNOPT source
  firewall holds — no SNOPT/LUSOL source informs anything here].

**Effort** (rough Lean lines, new work beyond what exists): 50 / 150 / 300 /
500+. **Formalizability:** NOW (a usable abstract model exists or is routine)
/ NEEDS A MODEL FIRST (names the model) / NOT FORMALIZABLE (says why).
**Disposition:** CONFORM (change code to meet the published hypothesis) /
PROVE (the departure is sound — prove it directly) / LABEL+SAFEGUARD (ship
labeled with a guard; prove the guarded form).

---

## 1. SQP funnel (`FunnelStrategy`, the default and only shipped SQP strategy)

### SF-1. KLV funnel acceptance — feasibility theorem (h → 0), quadratic-model upgrade
- **Where:** `src/sqp/globalization/funnel.cpp:33–115` — Eq. (8) `:63`,
  restoration signature `:66–74`, switching Eq. (10) `:86`, Armijo Eq. (11)
  `:89–94`, h-type Eq. (12) `:98`, width update Eq. (13) `:109`; constants =
  KLV Table 1 verbatim (`include/hven/detail/sqp/globalization/funnel.h:90–118`:
  τ̄ 100, κ̄ 1.25, δ 0.999, σ 1e-4, β 0.99, κ 0.5); model
  `pred_df = −(gᵀp + ½pᵀHp)` = KLV (6b) (`src/sqp/sqp_solver.cpp`, predictor;
  verified by sqp-rep A.6).
- **Published reference:** KLV26 Theorem 1 (feasibility: h → 0 under the
  (16)/(17) dichotomy) [held].
- **Hypotheses met / not met:** the acceptance tests, constants and update are
  a faithful transcription (sqp-rep A.7, order-exact); judged steps meet
  (16)/(17). The paper's printed standing hypothesis h^(k+n) ≤ βτ^(k) is NOT
  an invariant of Algorithm 2 (review-confirmed paper finding: a defect in
  applicability, not falsity); the corrected hypothesis h_k ≤ τ_k is what the
  code maintains for judged commits (`funnel.cpp:63` enforces (8) on every
  accepted trial).
- **Abstract statement:** funnel membership invariant + width monotonicity +
  h → 0 along every commit-free run — PROVED for the linear-in-α model
  [`KLV_theorem1`, `F1_funnel_invariant`, `klv_lawful`]. **New work:** restate
  and re-prove with the QUADRATIC model m_f(d) = −(gᵀd + ½dᵀHd) (the review's
  M1 gap), i.e. a model interface in which the switching threshold δh² and
  the Armijo certificate are stated against an abstract `pred_df` oracle with
  the two axioms Theorem 1 actually uses (finiteness; same model in (10) and
  (11)).
- **Effort:** 300 (model-interface generalization + re-threading the run
  theorems). **Formalizability:** NOW. **Disposition:** PROVE (the
  transcription is faithful; the proof closes the linear-model caveat and
  gives v0.2.1 its headline h → 0 statement at the code's own model).

### SF-2. Restoration signature — hven's five-conjunct trigger (sqp-rep #15, UD)
- **Where:** `funnel.cpp:66–74` (conjuncts (b)–(e));
  `funnel.h:152` (`kRestoreMinRejections = 4`); coupled to the shrink factor
  `kTrShrinkFactor = 0.5` (`trust_region.h:28`).
- **Published reference:** replaces KLV26's trigger set {QP infeasible
  (Alg. 5), α < α_min (Alg. 4)}; FL02 §3 remarks restoration is entered
  "usually after rejecting a number of consecutive steps" [held].
- **Hypotheses met / not met:** KLV's Lemma 5 hypothesis ("Δ sufficiently
  small") is discharged by count ≥ 4 ≡ radius factor ≤ 2⁻⁴ under shrink 1/2 —
  an hven quantification with an in-code derivation, never A/B-measured.
- **Abstract statement** [sqp-rep F4]: (a) with `rejections_at_iterate` = 0,
  judge never returns kRestore; (b) the signature fires only on trials that
  already failed Eq. (8), so no accepted step is ever converted into a
  restoration request; (c) monotone in the rejection count (the gate only
  delays, never creates, requests); (d) the coupled-constant identity
  (1/2)^r ≤ 1/10 ⟺ r ≥ 4.
- **Effort:** 50–150. **Formalizability:** NOW (pure predicate logic over the
  judge relation). **Disposition:** PROVE (fail-safety); the lever's value
  stays empirical (signature-off battery is the register's business).

### SF-3. Full-step warm mode — safety envelope (sqp-rep #21, UD, default ON)
- **Where:** `funnel.cpp:58–60` (judge bypass), `funnel.h:418–425`
  (`begin_full_step`), arming `src/sqp/sqp_solver.cpp:9607–9612` (kWarm only,
  funnel only); watchdog exit `sqp_solver.cpp:9706–9708` — re-base argument
  clamped `std::min(violation, width)`; mode cleared by resume
  (`funnel.cpp:132`); option `include/hven/sqp/sqp_options.h:182`.
- **Published reference:** none — no comparator ships an
  accept-every-finite-trial warm mode (sqp-rep #21); motivation
  Kungurtsev & Diehl 2014 [not verified against the paper — not held
  locally]; KLV26 §5.3 names a watchdog only as a Maratos remedy.
- **Hypotheses met / not met:** while armed, NO funnel inequality constrains
  committed iterates — KLV Theorem 1's premise fails for the armed segment
  (`funnel.cpp:58–60` returns accept before every test). The watchdog exit is
  width-monotone (the clamp at `:9706–9708`); the mode never certifies (the
  four-conjunct KKT test is unchanged, `sqp_solver.cpp:697–790`).
- **Abstract statement** [sqp-rep F5]: (a) armed judge ≡ accept-finite and
  never mutates τ; (b) if the watchdog residual strictly decreases each
  major, neither exit fires, so the mode can persist to the budget; (c) at
  watchdog exit τ⁺ ≤ τ (the clamp); (d) the mode never certifies. Plus the
  NEW coupling fact this menu adds: F5 is the reachability route for SR-2's
  width widening (an iterate committed with h > 10·τ is only reachable under
  this mode), so proving (c) + SR-2's corrected resume contraction closes the
  system-level width story.
- **Effort:** 150. **Formalizability:** NOW (extend the run model with an
  armed-mode segment and the watchdog exit map). **Disposition:**
  LABEL+SAFEGUARD — ship labeled (research tier already), prove envelope
  (a)–(d) as the guard's contract; the on/off A/B stays with the register.

### SF-4. Non-finite rollback + width retraction (sqp-rep #22, JD)
- **Where:** `funnel.h:441–449` (`retract_last_judgement`), `:451`
  (`note_unjudged_commit`); rollback drivers `sqp_solver.cpp` (nonfinite
  commit region; pinned by `SqpSolverNonfiniteRollback.*`). Strategy-interface
  gap: retraction is FunnelStrategy-only via `dynamic_cast` (sqp-rep App C.2).
- **Published reference:** none (compensates the values-only trial economics
  of sqp-rep #1); class evaluates derivatives before final accept.
- **Abstract statement:** retraction soundness — for every judge call,
  `retract_last_judgement ∘ judge = id` on the width state, and a rolled-back
  commit leaves the strategy state equal to the pre-judge state; hence the
  committed-iterate set of the rollback-equipped driver equals that of a
  driver that never committed the non-finite point.
- **Effort:** 50–150. **Formalizability:** NOW. **Disposition:** PROVE; the
  interface gap (a second strategy gets no retraction) is a finding to CONFORM
  on the day a second strategy ships (lift retraction into the interface) —
  not Lean work now.

### SF-5. Box invariance of the funnel measure (sqp-rep F6)
- **Where:** h = ‖c_E‖₁ + Σ max(0, c_I⁺) with NO bound terms; QP box hard
  (`sqp_solver.cpp:1181–1210` region), failure-step gate requires in-box
  (`qp_failure_is_retryable`, `sqp_solver.cpp:1291`), elastic folds TR into
  the original box only (`elastic.h:182–190` region), restoration carries the
  box, start point projected.
- **Published reference:** KLV26 assumes bounds-only NCO feasibility of
  iterates; hven derives it.
- **Abstract statement:** every driver-committed iterate satisfies
  l ≤ x ≤ u (up to the documented box-rounding re-projection), hence the
  bound-free h is the correct KLV h. An invariant proof over the commit
  sites enumerated by sqp-rep A.6.
- **Effort:** 150 (needs a driver-level state machine listing commit sites).
  **Formalizability:** NOW. **Disposition:** PROVE.

### SF-6. Zero-step short-circuit with the TR-inactive conjunct (sqp-rep #20)
- **Where:** `sqp_solver.cpp` (~`:11290` region; kernel no-motion ∧ TR
  inactive → accept unjudged + adopt multipliers); `funnel.h:451`
  (`note_unjudged_commit`).
- **Published reference:** KLV26 Alg. 2 "‖d‖ = 0 → acceptable" [held]; the
  TR-inactive conjunct is hven's refinement (a TR-truncated zero certifies
  nothing).
- **Abstract statement:** if d = 0 solves QP(x, Δ) with Δ inactive, then x is
  a KKT point of the QP model at x, so the unjudged accept commits a point
  whose h and f are unchanged — funnel invariants trivially preserved;
  conversely with Δ active the implication fails (counterexample), which is
  the refinement's justification.
- **Effort:** 50. **Formalizability:** NOW. **Disposition:** PROVE (the
  refinement is sound AND strictly necessary — both halves are cheap).

### SF-7. Two funnels under one citation (strat F10) — per-engine contraction constants
- **Where:** SQP β = 0.99 (`funnel.h:110`) vs IPM β = 0.9999
  (`include/hven/detail/ipm/globalization/funnel_acceptance.h:20`).
- **Status:** the contraction-rate lemmas are PROVED
  [`klv_contract`, `max_contract`, ρ = 1 − (1−β)(1−κ)]; what remains is
  instantiation at both constant sets (ρ = 0.995 vs 0.99995) as named
  corollaries, so the cross-engine claim "which funnel" is a checked artifact.
- **Effort:** 50. **Formalizability:** NOW. **Disposition:** PROVE
  (instantiate); the constants decision itself is the register's A/B.

---

## 2. SQP QP-step hypotheses — stationarity (the F12 program) and failed-QP trials

### SQ-1. Stationarity needs a Cauchy-decrease safeguard, a Δ° reset, and bounded multipliers (strat F12 — the prior finding this menu carries)
- **Where (the three gaps, all verified in this tree):**
  (i) no Cauchy-type decrease condition on ANY offered step class —
  `funnel.cpp:47–114` applies only the non-finite guard and (8)/(10)/(11)/
  (12)/(13); `include/hven/detail/sqp/qp_inexact_acceptance.h:39–64` checks
  residuals/signs/curvature at κ = 0.1 but no decrease; the failed-QP gate
  asks only `pred > 0` or violation-halving
  (`sqp_solver.cpp:11236–11238`, `trust_region.h:67`);
  (ii) no start-of-major radius reset to a floor Δ° — the radius only shrinks
  (`trust_region.h:28`) or conditionally grows (`:37–55`); `trust_region_min`
  is an exit floor (`sqp_solver.cpp:12449`), not Δ°;
  (iii) nothing bounds the multiplier estimates.
- **Published reference:** KLV26 Theorem 2 and Lemmas 4/5 (stationarity,
  trust-region variant; inherited from FLT02 Lemma 5 / Theorem 7) and
  Remark 1 (the GLOBAL-QP-solution hypothesis may be replaced by a Cauchy-
  point decrease) [held — all spot-verified in the journal PDF this pass].
- **Hypotheses met / not met:** Theorem 1 (h → 0) needs nothing from the
  step — met (SF-1). Theorem 2 assumes the global QP solution or Cauchy
  decrease — NOT met: with a nonconvex QP, a certified LOCAL minimizer can
  carry negative predicted reduction (F12's witness: q(d) = −d − d²/2 on
  |d| ≤ Δ, 1 < Δ < 2, at d = −Δ) and is accepted as an h-type step — exactly
  the event FLT02 Theorem 7 rules out. v0.2.0 docs deliberately claim h → 0
  only (disposition of 2026-12-13).
- **Abstract statements (the v0.2.1 package, three layers):**
  1. *Safeguard contract* (NOW, 150): a Cauchy-decrease postcondition
     pred(d) ≥ c₁‖g_Δ‖·min(Δ, ‖g_Δ‖/‖H‖) (Gould–Toint-style (2.24) form
     [GT held — verify the exact display number against the held PDF when the
     statement is drafted], nondecreasing in Δ) as a predicate on every
     offered step class (kOptimal, kInexact, failed-QP), plus its two cheap
     lemmas: the global QP solution satisfies it; it excludes F12's negative-
     pred witness.
  2. *Δ° reset well-ordering* (NOW, 150): with the reset, the inner loop at
     each major is finite and the radius sequence cannot be summable-forced
     to 0 across majors — the structural fact FLT02 Theorem 7's proof draws
     from its Lemma 5 neighborhood argument.
  3. *Stationarity theorem for the guarded algorithm* (NEEDS A MODEL FIRST,
     500+): KLV26 Theorem 2's dichotomy for the hven TR funnel with safeguard
     + reset + bounded-multiplier hypothesis. Model needed: a criticality
     measure χ and the quadratic-model trust-region run model (SF-1's
     upgrade is its prerequisite).
- **Effort:** 150 + 150 + 500+. **Formalizability:** layers 1–2 NOW, layer 3
  NEEDS A MODEL FIRST (TR-funnel stationarity model over SF-1's quadratic
  interface). **Disposition:** LABEL+SAFEGUARD — exactly the recorded
  v0.2.1 plan: ship the Cauchy safeguard + Δ° reset + bounded-multiplier
  assumption WITH the Lean statements; h → 0-only remains the claim until
  layer 3 lands.

### SQ-2. Failed-QP iterate offered as a funnel trial (sqp-rep #11, DC, default ON)
- **Where:** gate `sqp_solver.cpp:11223–11228` (lever ∧ walk-owned ∧ not
  full-step ∧ no certificate refusals ∧ retryable ∧ p ≠ 0); admission
  `:11236–11238` (`pred > 0` OR h-halving, `kFailureStepViolationFactor =
  0.5`, `trust_region.h:67`); judged by the UNCHANGED strategy; kRestore read
  as rejection; multipliers kept; no radius growth (`trust_region.h:37–41`
  `failure_step` short-circuit); no SOC. Option
  `sqp_options.h:386` (default true).
- **Published reference:** unanimous class counter-practice — SNOPT finishes
  the frozen reduced QP first (GMS05 §6.3, UG p.78 [held]); FL02/FLT02/KLV26
  never use a failed QP's step [held].
- **Hypotheses met / not met:** the funnel's own invariants survive — every
  accepted failure step passed (8)-(13) at genuine values. What fails is
  KLV's premise that d solves QP(x, Δ): Lemma 5 / inner-loop well-posedness
  and the local rate no longer apply to such majors, and the signature's
  conjunct (c) reads a pred_df that is not a QP-solution's model decrease.
- **Abstract statement** [sqp-rep F3]: separation theorem — on any judged-
  commit run containing failure-step majors, h → 0 still holds (Theorem 1
  uses only (16)/(17) on accepted steps, independent of step provenance),
  while the stationarity hypotheses fail on exactly the failure-step majors.
  NOTE: SQ-1's safeguard contract subsumes the open gate question — a
  failure step passing the Cauchy postcondition re-enters the theory, which
  turns the audit's open G1 gate into a theory-derived gate.
- **Effort:** 150 (on top of SF-1's model). **Formalizability:** NOW.
  **Disposition:** LABEL+SAFEGUARD — prove F3 now; adopt SQ-1's Cauchy
  postcondition as the step gate (the theory-aligned form of the pending
  empirical decision), with removal-on-failure = flip the default (one line).

---

## 3. SQP restoration and the resume (hand-back)

### SR-1. Resume width re-base can widen (sqp-rep #31 / F1 — PROVED), and the corrected run-level statement
- **Where:** `funnel.cpp:117–133` — unconditional Eq. (13) re-base `:129`;
  base-class default `funnel.h:264` (`resume_from_restoration(h) { reset(h); }` —
  the re-initialize every published switch-back forbids, live only for a
  hypothetical second strategy).
- **Published reference:** KLV26 Alg. 2 restoration exit — subproblem
  feasible ∧ h(x̂) ≤ β·min(τ, h(x_resto)), THEN the ordinary funnel test
  [held]; FL02 §3.4 unblocking u ← max(h, u/10) (envelope never grows)
  [held].
- **Hypotheses met / not met:** hven skips all three KLV exit requirements
  (sqp-rep A.2). The widening identity is PROVED (faithfulness-reviewed):
  h_r > τ ⇒ τ⁺ − τ = (1−κ)(h_r − τ) > 0 and the resumed point sits outside
  the re-based funnel [`rebase_widens`].
- **Abstract statement (NEW — the corrected model the review's blockers
  demand):** re-state `ReductionResume` against the REQUESTING ITERATE's
  violation (`excursion_h_in` bound at `sqp_solver.cpp:7364`, comparison
  `h_r ≤ 0.1·excursion_h_in` at `:8444`, box conjunct `:8443`,
  no-claim conjunct `:8445–8447`) with the per-solve resume cap
  (`max_restoration_entries = 10`, `sqp_options.h:544`; entry rule
  `restoration.h:129–132` applied at `:7214–7222`). Then prove the review's
  algebra as theorems: (i) if the requesting iterate has membership
  (h_entry ≤ τ), the shipped gate forces τ⁺ ≤ [κ + 0.1(1−κ)]τ = 0.55·τ — a
  uniform contraction — and the clamp candidate is INACTIVE; (ii) the only
  widening route runs through a committed iterate with h > 10τ, i.e.
  through SF-3's armed mode; (iii) with the cap, every shipped solve performs
  ≤ 10 resumes, so the abstract infinite-resume counterexamples say nothing
  about a shipped solve.
- **Effort:** 150–300. **Formalizability:** NOW (fixes an existing model).
- **Disposition:** two sound endpoints, per the maintainer's per-strategy-repair
  license — (a) PROVE the corrected statement (i)–(iii) and ship as-is with
  SF-3's envelope guarding the membership hypothesis, or (b) CONFORM: the
  one-line width clamp (exactly what the watchdog caller already does at
  `sqp_solver.cpp:9706–9708`) or KLV's own exit test, making Eq. (13)
  contractive by construction. Menu recommendation: **CONFORM (clamp) +
  PROVE the clamped form** — cheapest theory-restoring move; the unclamped
  re-base has no battery win on record to defend.

### SR-2. Feasibility-arm resume (sqp-rep F2 — pointwise lemmas PROVED)
- **Where:** `sqp_solver.cpp:8435` (`feasible_resume` = inf-norm KKT
  feasibility ≤ feas_tol), re-base as SR-1.
- **Status:** `rebase_le_iff`, `rebase_feasibility_arm`, `l1_le_card_mul`,
  `klv_width_below` PROVED. Remaining: the run-level composition with SR-1's
  corrected relation (one statement; folds into SR-1).
- **Effort:** 50 within SR-1. **Disposition:** PROVE (close with SR-1).

### SR-3. Restoration entry rule — finitely many resumes, refusal terminal
- **Where:** `restoration.h:129–132` (`restoration_entry_admissible`:
  entries < max ∧ (entries == 0 ∨ an accepted step since the last resume));
  applied `sqp_solver.cpp:7214–7222`; refusal → `kRestorationRefused` ends
  the solve; marks `:8481–8483` (`accepted_at_resume`).
- **Published reference:** in-house (KLV26 has no entry budget; IPOPT's
  restoration is unbudgeted) — the statement replaces nothing, it certifies
  the driver's own well-foundedness.
- **Abstract statement:** on every solve, restoration entries ≤ 10 and
  between consecutive resumes at least one accepted step occurs; hence the
  phase-switch graph is well-founded and "infinitely many resumes" is
  unreachable (the formal content of review blocker 2, promoted to a
  theorem).
- **Effort:** 50. **Formalizability:** NOW. **Disposition:** PROVE.

### SR-4. Restoration stall window (sqp-rep #32, UD) — guard soundness only
- **Where:** `restoration.h:44–60` (≥ 6 passes, 10% fall per window, running
  best; RF-1 ruling S-1).
- **Published reference:** none (FLT02 reads non-termination as local
  incompatibility; no stall measure anywhere in the class).
- **Abstract statement:** (a) the stall verdict requires ≥ 6 observed passes
  and a reference ≥ 5 passes back, so no single expensive pass can fire it;
  (b) monotone in the window length; (c) a run with best-h strictly
  decreasing by ≥ 10% per window never stalls. The 73 open slow/stall cells
  (LAKES mislabels included) are EMPIRICAL — not Lean work.
- **Effort:** 150. **Formalizability:** NOW. **Disposition:** PROVE the
  guard; the stall classes stay with the register's experiments.

### SR-5. Second-order infeasibility certificate (strat Q6/Q7; sqp-rep #33, JD)
- **Where:** `include/hven/detail/sqp/globalization/second_order_certificate.h:19–38`
  (REFUTE: composite h″(x; d) = Σ_viol σ_k q_k + Σ_kink |q_k| < 0 on a
  critical d ⇒ not a local minimizer of h; PASS: dᵀHd ≥ −tol on the critical
  cone with dᵀHd ≤ h″ ⇒ second-order necessary condition; dim C = 0 decision);
  escape budget `sqp_options.h:565` (`max_restoration_escapes = 3`).
- **Published reference:** none — the class certifies local infeasibility on
  first-order restoration stationarity alone (IPOPT, filterSQP, Uno; KLV26
  §5.1); the composite-curvature refutation is hven-original (ainf-v3).
- **Hypotheses:** cE, cI ∈ C² near x̄; exact kink/violated classification;
  exact Hessians.
- **Abstract statement:** strat Q6 (REFUTE soundness: h″(x̄;d) < 0 on a
  critical d ⇒ ∃t>0 small, h(x̄+td) < h(x̄); escape loop terminates in ≤ 3
  restarts, each strictly decreasing h) and Q7 (PASS implication in the
  max-over-multipliers sense; the dim-0 vacuity ruling V3-7).
- **Effort:** 300–500. **Formalizability:** NEEDS A MODEL FIRST — one-sided
  second directional derivatives of piecewise-C² composites (ℓ1 of C²
  functions plus max(0,·)); mathlib has the C² pieces but not the composite
  calculus; build a small nonsmooth-composite module first.
- **Disposition:** PROVE (it is the maintainer's exemplar of a provable design
  choice; the certificate is conservative and beyond-class, so CONFORM has
  no target).

### SR-6. Restoration failure-exit hand-back invariant (I1 no-worse)
- **Where:** `sqp_solver.cpp` I1 exit region (~`:8740–8770`; the exit reports
  the best-h point with feasibility no worse than entry; "a stopped phase
  never resumes" G2 note at `:8448–8450`).
- **Published reference:** FL02's restoration "makes no demands on f"
  [held]; the no-worse exit is hven's.
- **Abstract statement:** every restoration FAILURE exit hands back a point
  x with h(x) ≤ h_entry and the box held; the objective may be worse
  (deliberately unconstrained). Composes with SR-3 to give: the whole
  restoration subsystem never increases the solve's incumbent violation.
- **Effort:** 150. **Formalizability:** NOW. **Disposition:** PROVE.

---

## 4. SQP second-order correction

### SS-1. One-shot SOC on h-increasing rejects (sqp-rep #19, STD-conservative)
- **Where:** `sqp_solver.cpp:11529` (gate: kReject ∧ option ∧ h_new > h_old,
  one-shot, active-rows shift, ORIGINAL pred_df, same radius);
  `include/hven/detail/sqp/globalization/soc.h`.
- **Published reference:** FL02 §3.1 — SOC after EVERY filter rejection, as a
  sequence with rate cutoff r > 1/4 [held]; KLV26 §5.3 names SOC a needed
  remedy; hven is a conservative one-shot member.
- **Hypotheses met / not met:** the SOC trial is judged by the UNCHANGED
  funnel at genuine values, so acceptance soundness is inherited; reusing the
  original pred_df matches SLIQUE's practice (ratio recomputed with the
  original q_k(d_k)) [SLIQUE = Byrd–Gould–Nocedal–Waltz; not verified
  against the paper — not held locally].
- **Abstract statement:** SOC acceptance soundness as a special case of the
  generic judged-trial theorem (any trial judged by the unchanged strategy
  preserves the funnel invariants — SF-1's model already yields this);
  plus conservativity: hven's one-shot trigger set ⊆ FL02's every-rejection
  trigger set, so hven's SOC can only remove trials, never add commit
  routes.
- **Effort:** 50–150 (instantiation over SF-1's model).
  **Formalizability:** NOW. **Disposition:** PROVE.

---

## 5. SQP trust-region update

### ST-1. Growth-rule dominance (sqp-rep #16 / F11)
- **Where:** `trust_region.h:37–55` (`trust_region_grows`: never on failure
  steps, never TR-inactive/infinite; kRatio needs pred_df > 0 ∧ actual ≥
  0.75·pred); shrink ×0.5 on every reject (`:28`); restart 0.1·Δ0 after
  resume (`sqp_solver.cpp:12459`).
- **Published reference:** KLV26 Alg. 3 grows iff TR active on an accepted
  step [held]; CGT 2000 BTR Table 6.1.1 constants [not verified against the
  paper — book not held locally].
- **Hypotheses met / not met:** hven's conjuncts are strictly stronger, so
  hven-grows ⇒ KLV-grows; the converse fails by construction.
- **Abstract statement** [sqp-rep F11]: every radius trajectory hven produces
  is reachable by a KLV-compliant policy (dominance/simulation lemma); hence
  the deviation is conservative and cannot enlarge the step set.
- **Effort:** 50. **Formalizability:** NOW. **Disposition:** PROVE.

### ST-2. Radius well-ordering — the funnel's α_min answered by the floor
- **Where:** shrink `trust_region.h:28`; floor exit predicate
  `sqp_solver.cpp:12449` (`delta·0.5 < trust_region_min`); floor →
  restoration request (`:11282` region: "turns `trust_region_min` into a
  restoration request, at every budget"); noise-floor exit
  (`trust_region.h:31`).
- **Published reference:** KLV26 Alg. 4's α < α_min exit (TR form) [held].
  The proved IPM-side fact transfers: a KLV-model-derived α_min is ≤ 0
  inside the inner funnel [`funnelAlphaMin_nonpos_inside`], so a FLOOR (not a
  model formula) is the correct funnel-side terminal — which is exactly what
  the SQP driver ships.
- **Abstract statement:** every maximal rejection run is finite — at most
  ⌈log₂(Δ/Δ_min)⌉ shrinks reach the floor — and ends in exactly one of
  {accept, restoration request, floor/noise exit}; there is no third exit and
  no commit of a rejected trial (sqp-rep A.6's commit-site sweep, promoted to
  a theorem over the driver model). This is the SQP engine's structural
  superiority over the IPM's capped ladder (IC-1): the terminal answer
  exists by construction.
- **Effort:** 150. **Formalizability:** NOW (driver loop model shared with
  SF-5). **Disposition:** PROVE.

---

## 6. SQP elastic tier (funnel-coupled pieces)

### SE-1. Elastic funnel-restoration trigger — conservativity (sqp-rep #28, JD)
- **Where:** `funnel.h:487–495` (`elastic_step_requests_restoration`, strict
  at h_lin == β·width); call `sqp_solver.cpp:11499–11506`; option
  `sqp_options.h:439`.
- **Published reference:** none — it closes the gap KLV26 never has (KLV
  goes to restoration directly at the infeasible QP).
- **Abstract statement:** the trigger's `entry_admissible` conjunct makes it
  REFUSAL-EQUIVALENT to the shrink route: it never produces an outcome
  (refusal included) the radius-floor route would not eventually produce —
  an accelerator, not a new exit. Formal shape: trigger-fires ⇒ the
  floor-route run from the same state reaches an admissible restoration
  request with no intervening commit.
- **Effort:** 150. **Formalizability:** NOW. **Disposition:** PROVE.

### SE-2. Signed-slack elastic: no-loss + witness feasibility (sqp-rep #25 / F7; strat Q4)
- **Where:** `include/hven/detail/sqp/globalization/elastic.h:146–215`
  (violated rows only; ONE signed slack per violated equality; σ_j =
  max(1, |r_j|); TR folded into the original box only).
- **Published reference:** departs from SNOPT's v/w pair on all nonlinear
  rows (GMS05 §1.1 [held]), KLV26 §2.3's u/v pair FQP [held].
- **Abstract statement** [sqp-rep F7 + strat Q4]: (a) original-feasible steps
  stay feasible with s = 0; (b) the witness makes the elastic QP feasible at
  any radius; (c) the excluded set is exactly paid overshoot; (d) the scaled
  slack objective equals ρ·‖violation‖₁ in original row units; (e) exact-
  penalty threshold ρ > ‖λ*‖∞ ⇒ s = 0 at every elastic optimum.
- **Effort:** 150–300 (finite-dimensional LP/QP duality; (e) needs a small
  exact-penalty lemma). **Formalizability:** NOW. **Disposition:** PROVE;
  the pair-variant A/B stays empirical (header pre-authorizes the upgrade).

### SE-3. Open-relaxation price contamination + exhaustion predicate (sqp-rep F8; strat Q5)
- **Where:** `elastic.h:256–271` (multipliers carried only when closed;
  |λ_j| = ρ at open slacks), `:85–100` (symmetric exhaustion at the cap).
- **Abstract statement:** F8 (stationarity in an open slack forces
  |λ_j| = ρ — the price is the penalty parameter, not the problem's) and Q5
  (the exhaustion predicate's symmetry and ε-monotonicity).
- **Effort:** 50–150. **Formalizability:** NOW. **Disposition:** PROVE
  (zeroing is then the derived-correct policy, matching KLV Alg. 5's λ ← 0).

---

## 7. IPM shared line-search core (strategy-agnostic; both filter and funnel inherit)

### IC-1. Committed-rejected step (ipm-rep #29 / C.1, C.2 — the central DC; largely PROVED)
- **Where:** loop cap `include/hven/ipm/ipm_options.h:257`
  (`max_line_search_backtracks = 2`); generic loop
  `src/ipm/ipm_solver_globalization.cpp:1046–1094` (returns α one division
  past the last tested rung); dispatch
  `include/hven/detail/ipm/globalization/recovery_chain.h:126`; default chain
  = `NoopRecovery` → `kAcceptAsIs`
  (`include/hven/detail/ipm/globalization/noop_recovery.h:39`); commit
  `src/ipm/ipm_solver.cpp:5200` (`XSL += alpha * DXSL`, the ONE commit site);
  α_min deliberately absent
  (`include/hven/detail/ipm/globalization/switching_acceptance.h:76`);
  restoration wrap only when `restoration_mode != kOff`
  (`ipm_solver.cpp:1283–1284`).
- **Published reference:** WB05 Algorithm I, Remark 1/3, Lemma 5, (18) [held]
  for the filter; KLV26 Alg. 4's α_min-exit remark before Theorem 1 [held]
  for the funnel.
- **Hypotheses met / not met:** violates WB05's invariant (θ,φ)(x_k) ∉ F_k
  and the step-6 property, and KLV's membership invariant — PROVED not sound
  under either strategy on constructed runs [`T2_commit_not_sound`,
  `F2_commit_not_sound`]; the repair specification is PROVED sound for any
  cap with a sound fallback [`capRun_invariant`, `restoreFb_sound`,
  `stayFb_sound`]; per-strategy α_min facts PROVED [`alphaMin_pos`,
  `funnelAlphaMin_nonpos_inside`]; feasibility halves of both repaired
  theories PROVED [`WB_theorem1`, `KLV_theorem1`, `ipm_cap_theorem1`].
- **Remaining Lean work:** (a) strat Q1 — the extended-backtracks exponent
  arithmetic (tested set = {d⁻ʲ : j ≤ m(1+N)−1}, committed = d^(−m(1+N)) ∉
  tested set; `include/hven/detail/ipm/globalization/watchdog.h:33–49`) — 50;
  [CHANGED 2026-12-14, F-1: "committed = d^(−m(1+N))" is wrong for N ≥ 1. At
  f651ed1f8 the commit is the ORIGINAL ladder's d^(−m) in both regimes: the
  extended chain's exhaustion returns kAcceptAsIs without writing alpha
  (`ipm_solver_globalization.cpp:1557-1577`; commit `ipm_solver.cpp:5200`).
  (i) Extended backtracks OFF, the shipped default (max_extended_backtracks = 0,
  `ipm_options.h:244`): the committed rung d^(−m) is UNTESTED. (ii) ON: the
  committed point XSL + d^(−m)·DXSL was examined at extended call 0, rung 0,
  evaluated and REJECTED [CHANGED 2026-12-14, F-1b: was "rejected or
  un-evaluable"; an eval error diverts to the un-evaluable fallback,
  `ipm_solver.cpp:4811ff`, α → 0], and is committed anyway —
  committed despite rejection, not never examined. See
  `IpmConformed.committed_rung_tested_iff`.]
  (b) the W&B optimality half (Theorem 2) — see IF-2.
- **Effort:** 50 remaining at this entry. **Formalizability:** NOW.
- **Disposition:** CONFORM, per-strategy (the proved repair spec):
  filter — never-commit + α_min from the model in use (WB05 (18)/WB06 (23)) +
  terminal restoration that augments; funnel — never-commit + a BARE POSITIVE
  floor or iteration cap + the restoration phase switch (hven's stash/exit
  hooks already exist). The probe's 2→20 backtracks flip and the registered
  0.2.0 restoration decision are the empirical vehicle; SOC-exhaustion and
  extended-backtracks exhaustion (IR-2, IR-3) are the same transition and
  conform with it.

### IC-2. Lagrangian directional derivative in switching/Armijo (ipm-rep #30 / C.3)
- **Where:** `ipm_solver_globalization.cpp:1043` (`dirderiv =
  RHS.prim_dual_grad · DXSL.primals_slacks`, computed once, consumed by both
  strategies at `:1071`); the comment at `:1040–1042` still claims ∇φ_μᵀd
  (wrong whenever infeasible with nonzero multipliers — the audit's A.2
  identification stands in this tree).
- **Published reference:** WB05 model (10) m_k(α) = α∇φ_μᵀd (Lemma 3 (27b)
  consistency; §4.1's Lagrangian model (56) analysed only with its companion
  measure and bounded multipliers) [held].
- **Hypotheses met / not met:** (27b) fails at O(α) — PROVED
  [`T4_27b_fails`]; the weakened bound under ‖λ‖∞ ≤ Λ is PROVED
  [`T4_bounded_multipliers`, `T4_lemma1`]; hven enforces NO multiplier bound
  (λ_i unclamped — IC-4; LS init uncapped on the sparse path). Funnel side:
  no consistency lemma exists to break — classification bias only (ipm-rep
  A.4), probe-inert at smoke scale.
- **Abstract statement (remaining):** C.3's lemma chain — Lemmas 2/7/9/10's
  absorption under Λ < ∞ and the changed-constant Theorems 1–2; counterexample
  half under unbounded λ.
- **Effort:** 300–500 for the full chain; 50 for the corrected-model (27b)
  restoration. **Formalizability:** NOW (model exists).
- **Disposition:** CONFORM — the ∇φ-faithful correction is a few lines on
  quantities already in the KKT vector (comparator-faithful, probe-inert at
  smoke scale), THEN prove the restored (27b) (50 lines) instead of the
  500-line bounded-multiplier salvage. Fix the lying comment either way.

### IC-3. Two-sided slack reset vs the progress measures (ipm-rep #17/#31 / C.4)
- **Where:** `include/hven/detail/barrier/barrier_math.h:35–55` (two-sided
  reset; the θ every trial, the filter, the funnel and termination all see is
  the post-reset residual).
- **Published reference:** WMNO06 §3.3 (3.13) — every-trial reset UPWARD only,
  justified by "may only cause the merit function to decrease further"
  [held]; WB05 Lemma 3 (27a) [held].
- **Hypotheses met / not met:** the downward half has no precedent and no
  justification; whether θ_R keeps (27a) and whether a downward reset can
  RAISE φ_μ (−μ ln s grows as s falls) are open.
- **Abstract statement:** C.4 as stated — prove or refute (i) (27a) for θ_R;
  (ii) ∃ (x, s): φ_μ(x, R(x,s)) > φ_μ(x, s). Expectation: (ii) is a
  counterexample (the −μ ln s term), settling the question.
- **Effort:** 150–300. **Formalizability:** NOW.
- **Disposition:** PROVE-or-refute first; on refutation, CONFORM the reset to
  upward-only (WMNO's form — the justified half) or LABEL+SAFEGUARD the
  two-sided form behind the already-planned seam, proving the upward-only
  variant's merit-monotonicity as the guard.

### IC-4. Unclamped λ_i vs the Σ_k sandwich (ipm-rep #20 / C.5)
- **Where:** `src/ipm/ipm_solver.cpp:616–709` region (κ_Σ = 1e10 clamp on z
  only); `bound_set.h:91–107`; λ_i — the slack Hessian diagonal's v-role —
  escapes the clamp.
- **Published reference:** WB06 (16)–(17) with κ_Σ = 1e10; WB05 §4.3's
  sandwich (1/m_Σ)μ ≤ v x ≤ m_Σ μ as the primal-dual Hessian hypothesis
  [held].
- **Abstract statement:** C.5 — prove λ_i s/μ uniformly sandwiched along
  hven's iteration, or exhibit unboundedness. Expectation: counterexample
  (nothing enforces it).
- **Effort:** 150. **Formalizability:** NOW. **Disposition:** CONFORM
  (extend the κ_Σ projection to λ_i — cheap, class-unanimous), then prove the
  sandwich holds under the clamp (50 lines). Also removes IC-2's unbounded-λ
  exposure at its source.

### IC-5. Step-length rules preserve interiority (strat Q2); kNone totality (strat Q3)
- **Where:** `ipm_solver_globalization.cpp:933–961` region (step assignment
  per rule), `barrier_math.h:57–73` (fraction-to-boundary); kNone dispatch +
  stall detector `include/hven/detail/ipm/globalization/feasibility_stall.h:14–19`
  (window 50, growth 1.25).
- **Published reference:** Ipopt `alpha_for_y = primal` for the default [WB06
  held]; the three variants replace no published statement (uncited).
- **Abstract statements:** Q2 (all four rules keep every capped variable
  strictly positive for any α ∈ (0,1]; λ_e unprotected under kEqMultMax — the
  formal retire rationale) and Q3 (kNone makes the recovery dispatch
  identically false; the stall detector is the exact compensating rule, with
  its fire/never-fire characterization).
- **Effort:** 50–150 each. **Formalizability:** NOW. **Disposition:** PROVE
  (Q2 doubles as the retire justification the register wants for the Dual/
  Maximum variants).

---

## 8. IPM filter

### IF-1. Filter events — reset/retraction/μ-clear (ipm-rep C model↔code item 3; largely PROVED)
- **Where:** `include/hven/detail/ipm/globalization/filter_acceptance.h:17–30`
  (γ_θ 1e-5, γ_φ 1e-8, obj-max-inc 5, reset trigger 5, max resets 5), augment
  corner `:53–54` (open region — hven implements the strictness that repairs
  WB05's printed boundary erratum, PROVED [`T0_closed_region_not_lawful`,
  `strategy_lawful`]); clears-per-phase cap enforced in
  `ipm_solver_globalization.cpp` (~`:2145` region); μ-event reset
  `ipm_solver.cpp:4454–4456`.
- **Status:** Shrink-survival, finitely-many-clears no-cycling, and the
  infinite-clears counterexample are PROVED [`shrink_keeps`,
  `filter_no_cycle_of_member`, `clear_cycle_counterexample`].
- **Remaining statement:** budgeted-run finiteness — clears ≤
  5·(μ-events + 1) and μ-events ≤ max_iterations within one solve, so the
  period-4 cycle is unreachable in any terminating run (promote the audit's
  code-fact paragraph to a theorem over the event-schedule model).
- **Effort:** 50–150. **Formalizability:** NOW. **Disposition:** PROVE.

### IF-2. W&B Theorem 2 (optimality) for the repaired filter path
- **Where:** the post-IC-1 filter line search.
- **Published reference:** WB05 Theorem 2 (every limit point of the filter
  subsequence is feasible; some limit point is a KKT point under Assumptions
  G/B) [held].
- **Abstract statement:** the filter-side stationarity program — Lemmas
  7/9/10 and Theorem 2 over a criticality-measure model (χ as in WB05 §3.2).
  The filter half of the same second-stage program as SQ-1 layer 3.
- **Effort:** 500+. **Formalizability:** NEEDS A MODEL FIRST (criticality
  measure + the restoration oracle's χ-postcondition; shares infrastructure
  with SQ-1 layer 3). **Disposition:** PROVE (long-horizon; sequenced after
  IC-1's conform lands so the theorem is about the shipped path).

---

## 9. IPM funnel (the hybrid, opt-in — first-class per maintainer rule)

### IU-1. μ-event width wipe (ipm-rep #33(b) / C.9b — rule-level ANSWERED; code decision open)
- **Where:** `ipm_solver_globalization.cpp:1900–1921`
  (`initialize_bounds`: width = max(τ̄, κ̄θ₀) with compile-time τ̄ = 1.0, κ̄ =
  1.5, `funnel_acceptance.h:15–17`; `reset_bounds` restores the sentinel);
  μ-event site `ipm_solver.cpp:4454–4456`; μ appears nowhere in the formula.
- **Published reference:** KLV26's τ is monotone over the entire run [held];
  Uno's funnel `reset()` is a no-op (audit source read).
- **Hypotheses met / not met:** per-segment Theorem 1 holds (PROVED,
  `wipe_theorem1` for finitely many wipes); the fixed floor τ̄ = 1.0 matches
  the PROVED breaking counterexample's shape [`wipe_floor_counterexample`] —
  only solve-finiteness (budget, not structure) stands between the code and
  the broken case; the free→monotone handoff channel is structurally
  unbounded.
- **Abstract statement (remaining):** model hven's actual event schedule
  (advance events gated at θ ≤ 10μ; handoff events ungated) and prove the
  vanishing-bound variant max(c·μ, κ̄θ) restores cross-segment h → 0 on the
  advance channel — OR skip the model entirely by conforming.
- **Effort:** 150 (schedule model) or 0 (conform). **Formalizability:** NOW.
- **Disposition:** CONFORM — drop the wipe (KLV/Uno behavior: the funnel's h
  does not depend on μ, so the wipe has no funnel-theoretic motivation) or
  tie the floor to μ; the KLV-faithful variant experiment is already
  registered (strat §1.1 funnel row). Proving the shipped fixed-floor form
  is the one option the rule-level counterexample forecloses.

### IU-2. Width-update form: max (shipped) vs (13) (ipm-rep #33(c) / C.10 — PROVED; decision open)
- **Where:** `funnel_acceptance.h:54` (max-form update; `else βτ` branch is
  Uno's addition, not GT's — settled read-in-source/read-in-paper).
- **Status:** all three parts PROVED (`klv_contract`, `max_contract`,
  `max_contract_needs_membership`, `klv_update_le_any`, run-level
  `max_theorem1`): the max form loses nothing on commit-free runs; its entire
  extra exposure is membership — i.e. IC-1's commit.
- **Remaining Lean work:** none. **Disposition:** the proofs make the
  decision one-dimensional — after IC-1's CONFORM (never-commit), the two
  forms are theory-equivalent for Theorem 1 and the choice is the registered
  one-constant A/B; if any committed-out-of-funnel path survives, CONFORM to
  (13) (immune to re-widening, `klv_update_le_any`).

### IU-3. Funnel restoration exit — shipped (Uno) form vs KLV form (ipm-rep C.11 — pointwise PROVED; run-level gap)
- **Where:** `ipm_solver_globalization.cpp:1964–2005` (exit test
  θ ≤ τ_stash ∧ θ ≤ β·θ_ref; stash-and-freeze `:2000–2002`).
- **Published reference:** KLV26 Alg. 2 exit θ̂ ≤ β·min(τ_stash, θ_ref)
  [held].
- **Status:** `klvExit` and `ipmExit` PROVED — the shipped form keeps
  membership and monotonicity but loses the contraction factor ρ and the
  re-entry margin (can resume ON the boundary with zero width progress);
  run-level h → 0 under infinitely many phases is PROVED only for the KLV
  form [`klvResume_contractive`, `resume_contractive_theorem1`].
- **Abstract statement (remaining):** either (a) the shipped form plus the
  IPM's per-phase entry budget (2/phase) still yields h → 0 (budget-closed
  run statement), or (b) a counterexample run resuming on the boundary
  forever within the budget shape.
- **Effort:** 150. **Formalizability:** NOW. **Disposition:** CONFORM to the
  KLV exit (restore the β on the width half — one comparison; the proved
  run-level theorem then applies verbatim) unless (a) turns out true and
  cheap; note the review's N3 disclosure (the exit uses the Eq. (13) re-base
  where the generic model applies the strategy's own update) carries into
  whichever statement is drafted.
- **Status note (2026-12-14, review fix round):** two sentences above are
  STALE. (i) "can resume ON the boundary with zero width progress" — the
  shipped exit also tests `θ_r ≤ β·θ_ref` against the FROZEN entry reference
  (`ipm_solver_globalization.cpp:1964-1979`; `ipm_solver.cpp:3591-3600`,
  `:3687-3693`); with entry membership `θ_ref ≤ τ_stash` that already implies
  the KLV gate, so contraction (ρ = 0.99995) and the re-entry margin HOLD at
  the gated proximal exit (`shipped_exit_contract`,
  `ipm_shipped_exit_contract` in `IpmConformed`). (ii) "the proved run-level
  theorem then applies verbatim" — FALSE: `resume_contractive_theorem1`
  hardcodes KLV switching and `klvUpdate`, while the shipped IPM uses W&B (9)
  switching and the max update; a run theorem over the shipped relation is
  future work. The real open exposures are elsewhere (non-exhaustive): the
  nested and proximal near-feasible resumes skip the gate and still re-base
  (`ipm_solver.cpp:3557-3566`, `:3639-3658`); nested mode feeds the ∞-norm
  `θ_orig` into the ℓ1-width gate/re-base (`:3541-3544`, `:1816-1825`,
  `:1795-1796`); and entry membership can be broken by the untested
  exhaustion commit ([CHANGED 2026-12-14, F-1] untested at the shipped
  default; examined and not accepted with extended backtracks ON), the watchdog kArmed/kTrialRelax commits and kTrialRevert
  (`ipm_solver_globalization.cpp:1605-1620`, `:1633-1656`), and the unchecked
  `try_soft_feasibility_step` (`ipm_solver.cpp:4930-4936`). See
  `GlobalizationProofs/IpmConformed.lean` (IU-3 section) for the scoped
  contract and the exposure list; `shipped_resume_run_counterexample` is
  withdrawn.

---

## 10. IPM restoration and recovery links

### IR-1. Restoration OFF voids well-definedness (ipm-rep #36 / C.6)
- **Where:** `ipm_solver.cpp:1283–1284` (the wrap exists only when ≠ kOff;
  default kOff); entry budget 2/phase + near-feasible guard
  (`feasibility_switch_recovery.h:40–43`).
- **Published reference:** WB05 Remark 1/§2.3 (the inner loop's only exits);
  KLV26's remark before Theorem 1 (restoration switch at α < α_min) [both
  held].
- **Abstract statement:** C.6 — near-immediate given IC-1's machinery:
  without the terminal, any total extension of the inner loop generates
  sequences outside both theories' premises; the probe's never-commit-stall
  arm is its empirical echo.
- **Effort:** 50. **Formalizability:** NOW. **Disposition:** CONFORM — run
  the REGISTERED 0.2.0 one-field `l1_nested` decision as IC-1's terminal answer
  (never-commit needs it); the Lean statement documents why it is not
  optional.

### IR-2. SOC exhaustion takes the original rejected step (ipm-rep #34)
- **Where:** `include/hven/detail/ipm/globalization/soc.h:119` (on
  stagnation/cap the originally-rejected step is taken; per-correction test
  `:66`, κ_soc = 0.99 `:21`).
- **Published reference:** WB06 §2.4-style SOC with backtracking resumed on
  failure (IPOPT practice) [held via WB06]; the exhaustion commit is IC-1's
  transition.
- **Disposition:** CONFORM with IC-1 (same fix, same proof — C.1's scope note
  already covers it). No separate Lean work.

### IR-3. Extended backtracks (strat Q1; decided 2026-12-13: KEEP+LABEL in 0.2.0)
- **Where:** `watchdog.h:33–49` (external trials continue the geometric
  ladder).
- **Abstract statement:** Q1 — tested set vs committed exponent; the
  invariant violation is cap-independent. **Effort:** 50.
  **Formalizability:** NOW. **Disposition:** LABEL+SAFEGUARD per the maintainer
  decision — its fate is decided WITH IC-1's fallback work; Q1's proof is the
  decision's theory input.

### IR-4. Watchdog revert (strat Q8; ipm-rep #35)
- **Where:** `watchdog.h:23` (trigger 10), `:147–156` (shortened-iteration
  counting — hven narrows "shortened" to dispatched full/forced rejections),
  revert/no-op commit (snapshot restore; α = 0 no-ops `ipm_solver.cpp:5200`).
- **Published reference:** Chamberlain–Powell–Lemaréchal–Pedersen 1982
  [not verified against the paper — not held locally]; constants per WB06's
  account.
- **Abstract statement:** Q8 — revert restores a previously strategy-accepted
  state exactly; committed-iterate set ⊆ accepted ∪ (≤ 3 relaxed per
  activation).
- **Effort:** 150. **Formalizability:** NOW. **Disposition:** PROVE (the
  narrowing is the hven-original part; the ON/OFF default is empirical).

### IR-5. Condensed l1 restoration — step identity (ipm-rep #37 / C.8)
- **Where:** `include/hven/detail/ipm/globalization/l1_restoration.h:88–112`
  (disclosed deviations (a)–(f); condensed in-place, pivot ~1/μ).
- **Published reference:** WB06 §3.3's explicit elastic reformulation (IPOPT
  solves a separate nested instance) [held].
- **Abstract statement:** C.8 — block-elimination identity: the condensed
  system's (dx, dλ) equal the explicit-(p,n) system's in exact arithmetic;
  every divergence is floating-point, not algebraic. (STEENBRD's 116.7×
  objective miss stays empirical and gates the 0.2.0 decision.)
- **Effort:** 300 (block linear algebra is laborious in Lean).
  **Formalizability:** NOW (pure algebra). **Disposition:** PROVE — the
  identity isolates the condensation from the formulation in the STEENBRD
  diagnosis; proximal-switch restoration (ipm-rep #38) gets NO entry: it is
  opt-in, prose-justified, and has no crisp claim to formalize yet
  (NOT FORMALIZABLE as a convergence statement without a descent model no
  one has written — revisit if it survives its A/B).

---

## 11. IPM merit modes and the option lattice (brief — non-default)

### IM-1. Classic merit admits 2-cycles (strat Q11)
- **Where:** `ipm_solver_globalization.cpp:255–506` region (no sufficient
  decrease; f-OR-feasibility secondary rule).
- **Abstract statement:** Q11 — the lexicographic disjunction is not
  well-founded: exhibit smooth (f, c) and x ≠ x′ with ACC(x,x′) ∧ ACC(x′,x).
- **Effort:** 50–150. **Formalizability:** NOW. **Disposition:** PROVE as the
  formal retire rationale (the value is already a retire-candidate gated on
  tycho's pin). Modern merit (WMNO §3.1 / Curtis–Nocedal flexible [the
  latter not verified against the paper — not held locally]) is a faithful
  published method with zero integration evidence — model↔code assumptions
  only, no menu entry.

### IM-2. Validated option lattice (strat Q12)
- **Where:** `src/ipm/ipm_options.cpp:294–314` region (validate()).
- **Abstract statement:** Q12 — the valid set is exactly 10 of 16 triples;
  all presets lie in it. **Effort:** 50. **Formalizability:** NOW.
  **Disposition:** PROVE (turns the matrix's soundness boundary into a
  checked artifact).

---

## 12. Cross-cutting

### 12.1 Shared abstract models — where proofs amortize

1. **The generic acceptance-loop model** (`CapStep N r Fb` + sound-fallback +
   run invariants — EXISTS in Lean): already carries IC-1, IR-2, IR-3, and
   the per-strategy repair facts. Planned extensions, each serving several
   entries: (a) the QUADRATIC model interface (SF-1) — unlocks SQ-1, SQ-2,
   SS-1; (b) the SQP radius-driven outer loop (ST-2, SF-5, SR-6's driver
   state machine) — the SQP has no capped ladder, its loop IS the radius; (c)
   armed-mode segments (SF-3) composing with resume relations (SR-1); (d)
   event schedules (IF-1's budgeted clears, IU-1's wipe channels) over one
   "outer-event" relation.
2. **One exit/re-base specification, instantiated three ways** (KLV,
   IPM-shipped, SQP-shipped — ipm-rep C.11 + sqp-rep F1/F2; the shared
   `rebase` map EXISTS): SR-1/SR-2/IU-3 are the same family; drafting them
   against one specification is the single largest dedup on this menu.
3. **One α_min/terminal-action theory per strategy** (PROVED): filter —
   model-derived (18) positive at θ > 0; funnel — bare positive floor (IPM)
   or the radius floor (SQP, ST-2). This is the maintainer's per-strategy-repair
   rule made formal; every CONFORM in §7–§10 cites it.
4. **The stationarity program** (SQ-1 layer 3 + IF-2): both engines' second
   stage needs the same new infrastructure — a criticality measure, a
   restoration oracle with a χ-postcondition, and (SQP) the Cauchy-decrease
   step class. Budget them as one program, not two.
5. **The nonsmooth-composite module** (SR-5): one-sided second directional
   derivatives of ℓ1/max composites — self-contained, reusable for any
   future h-analysis.

### 12.2 The maintainer's optimality rule as this menu's frame

Filter entries are judged against WB05/WB06 only; funnel entries against
KLV26 (and GT for the update's lineage) only. No entry above asks the funnel
to satisfy a filter lemma or vice versa. Where one mechanism serves both
(IC-1, IC-2, IC-3), the entry carries BOTH theory verdicts and the repairs
differ by strategy — that is compliance with the rule, not duplication.
Dispositions were chosen to make EACH strategy optimal against its own
theory at minimum total proof cost: conform where the published hypothesis
is one line away and the departure has no recorded win (SR-1 clamp, IC-2,
IC-4, IU-1, IU-3, IR-1); prove where the departure is in-house and sound
(SF-2, SF-4..7, SR-3..6, SS-1, ST-1..2, SE-1..3, IR-4, IR-5); label+safeguard
where a mode is deliberately outside the theory and bounded (SF-3, SQ-2,
IR-3, and SQ-1's phased stationarity plan).

### 12.3 Status summary

| # | Entry | Effort (new) | Formalizable | Disposition |
|---|---|---|---|---|
| SF-1 | KLV h→0, quadratic model | 300 | NOW | PROVE |
| SF-2 | restoration signature | 50–150 | NOW | PROVE |
| SF-3 | warm full-step envelope | 150 | NOW | LABEL+SAFEGUARD |
| SF-4 | rollback/retraction | 50–150 | NOW | PROVE |
| SF-5 | box invariance of h | 150 | NOW | PROVE |
| SF-6 | zero-step short-circuit | 50 | NOW | PROVE |
| SF-7 | two-funnel constants | 50 | NOW | PROVE |
| SQ-1 | Cauchy/Δ°/bounded-λ (F12) | 150+150+500+ | 2×NOW + MODEL | LABEL+SAFEGUARD |
| SQ-2 | failed-QP trials (F3) | 150 | NOW | LABEL+SAFEGUARD |
| SR-1 | resume widening, corrected | 150–300 | NOW | CONFORM (clamp) + PROVE |
| SR-2 | feasibility-arm resume | 50 | NOW | PROVE |
| SR-3 | entry rule well-founded | 50 | NOW | PROVE |
| SR-4 | stall-window guard | 150 | NOW | PROVE |
| SR-5 | 2nd-order certificate | 300–500 | MODEL (nonsmooth) | PROVE |
| SR-6 | failure-exit hand-back | 150 | NOW | PROVE |
| SS-1 | SOC soundness | 50–150 | NOW | PROVE |
| ST-1 | growth dominance | 50 | NOW | PROVE |
| ST-2 | radius well-ordering | 150 | NOW | PROVE |
| SE-1 | elastic trigger conservativity | 150 | NOW | PROVE |
| SE-2 | signed-slack no-loss/witness | 150–300 | NOW | PROVE |
| SE-3 | price contamination/exhaustion | 50–150 | NOW | PROVE |
| IC-1 | committed-rejected (rest) | 50 | NOW | CONFORM (per-strategy) |
| IC-2 | Lagrangian dirderiv | 50 (after fix) | NOW | CONFORM |
| IC-3 | two-sided slack reset | 150–300 | NOW | PROVE-or-refute → CONFORM |
| IC-4 | λ_i clamp / sandwich | 150 | NOW | CONFORM |
| IC-5 | Q2 interiority + Q3 kNone | 50–150 ×2 | NOW | PROVE |
| IF-1 | filter events, budgeted | 50–150 | NOW | PROVE |
| IF-2 | W&B Theorem 2 | 500+ | MODEL | PROVE (long) |
| IU-1 | μ-event wipe | 150 or 0 | NOW | CONFORM |
| IU-2 | max vs (13) update | 0 | done | A/B (post-IC-1) |
| IU-3 | restoration exit form | 150 | NOW | CONFORM (KLV exit) |
| IR-1 | restoration-off C.6 | 50 | NOW | CONFORM (0.2.0 decision) |
| IR-2 | SOC exhaustion | 0 | with IC-1 | CONFORM |
| IR-3 | extended backtracks Q1 | 50 | NOW | LABEL+SAFEGUARD |
| IR-4 | watchdog revert Q8 | 150 | NOW | PROVE |
| IR-5 | condensation identity C.8 | 300 | NOW | PROVE |
| IM-1 | classic-merit 2-cycle Q11 | 50–150 | NOW | PROVE (retire support) |
| IM-2 | option lattice Q12 | 50 | NOW | PROVE |

Rough total of NOW-formalizable new work: ~2,500–3,500 Lean lines; the two
MODEL-first programs (stationarity; nonsmooth composites) are 500+ each and
are v0.2.1-plus-one candidates unless the maintainer pulls them forward.

---

## 13. What got lighter treatment

IPM merit modes (IM-1/2 only — kMerit/kFlexible have zero integration
evidence and are the register's problem before the formalizer's);
proximal-switch restoration (no crisp claim yet — declared NOT FORMALIZABLE
above); the far-slack guards (ipm C.7) and other linear-algebra-tier items —
out of this menu's globalization scope; QP-engine internals (walk/SSN/IPQP
tiers, strat Q9/Q10) — QP tier, not globalization, except where SE-2/SE-3
touch the elastic surface.

## 14. Papers to obtain (cited above from memory or via the audits' secondary reads)

1. Chamberlain, Powell, Lemaréchal, Pedersen 1982 (the watchdog) — IR-4.
2. Byrd, Curtis, Nocedal 2008 (inexact SQP, Test I) — qp_inexact_acceptance's
   anchor (sqp-rep F9); needed if that contract is ever queued.
3. Curtis & Nocedal 2008 (flexible penalty) — IM-1's sibling.
4. Kungurtsev & Diehl 2014 (warm-start full-step motivation) — SF-3.
5. Conn, Gould, Toint 2000, *Trust-Region Methods* (BTR Table 6.1.1; the
   Cauchy-decrease canon) — ST-1, SQ-1 layer 1.
6. Byrd, Gould, Nocedal, Waltz (SLIQUE / Algorithm 2) — SS-1's one-shot
   precedent.
7. Fletcher, Gould, Leyffer, Toint, Wächter 2002 (FGLTW, SIOPT 13(3)) —
   normal/tangential decomposition; alternative Cauchy-style proof line for
   SQ-1 layer 3.
8. Nocedal, Wächter, Waltz 2009 (adaptive barrier) — IU-1's governor context.
9. Oettli & Prager 1964 — sqp-rep F10's backward-error contract (only if
   queued).
10. Cipolla & Gondzio (proximal IPM regularization); Yamashita–Fukushima
    2001 / Fan–Yuan 2005 (LM rates) — restoration-curvature context, low
    priority.
11. Uno paper (arXiv 2406.13454) — lineage notes only; source already read
    at pin by the audits.
12. W&B local-convergence companion (SIAM J. Optim. 2005, pp. 32–48 per
    WB05's reference list) — would anchor a provable fraction-to-boundary
    τ → 1 local statement (ipm-rep #18), currently empirical-only.

— End of menu. 39 entries (SF 7, SQ 2, SR 6, SS 1, ST 2, SE 3, IC 5, IF 2,
IU 3, IR 5, IM 2, cross-cutting 3 programs). Survey only; no proofs here.

---

**2026-12-14 append (IF-2 proof push, F-dispositions decided 2026-12-14 — labels, no proofs):**

- **IF-2/F2 label — θ_min switching gate: conforms to the published variant.** hven's
  `compute_switching_holds` (ipm_solver_globalization.cpp:1795-1807) tests WB05 (9) only when
  `θ_k ≤ θ_min` — this is the published implementation variant: WB05 Remark 4, and WB06
  (Wächter & Biegler, Math. Program. 106(1), 2006) §2.3, the θ_min-gated switching condition
  (WB06 (19)) with θ_min/θ_max initialized per WB06 §2.3/(21)-lineage bounds (hven:
  `θ_min = 1e-4·max(1,θ₀)`, `θ_max = 1e4·max(1,θ₀)`, switching_acceptance.h:22-25). Kept as
  shipped; the Lean filter statements model the ungated (9) and are tail statements (θ → 0
  makes the gate eventually inactive) — see filter-criticality-statements.md F2.
- **IF-2/F5 label — filter reset heuristic: a VARIANT of the published IPOPT heuristic**
  [label corrected same day per the faithfulness review; the earlier label is updated
  accordingly]. hven's `register_accepted_step` counter (ipm_solver_globalization.cpp:
  2136-2153; ≤ 5 resets/phase, filter_acceptance.h:28-31) counts successive ACCEPTED
  iterations whose LAST rejection was filter-caused; WB06 §3.2 ("Two Accelerating
  Heuristics") Case I (p. 37) triggers on MORE THAN FOUR successive iterations whose FIRST
  trial was rejected, AND additionally requires `θ_max > θ(x_{k+1})/10` and that the last
  unsuccessful backtracking trial was rejected by the filter (A-5.3) before re-initializing
  [filter-rejection condition added on the scoped re-review, 2026-12-14]. Neither the counted
  event (hven reads the filter cause on every counted iteration; WB06 counts first-trial
  rejections and reads the filter cause on the last iteration only) nor the θ condition
  matches, so this is a variant of, not an instance of, the published heuristic. Bounding mechanism also differs:
  WB06 bounds resets by shrinking `θ_max ← 0.1·θ_max`; hven by a hard per-phase count cap.
  Both are finite-perturbation arguments — the Lean fact is
  `IpmFilterBudget.clears_eventually_stop` (green): after the last clear the reference
  (clear-free) analysis applies to the tail; that fact is indifferent to which trigger
  variant fires the resets.

Citations are by author-year + section/display number only; no text copied. Labels record
conformance of shipped heuristics to published variants — they license the WORDING of the
findings, not any new mathematical claim.
