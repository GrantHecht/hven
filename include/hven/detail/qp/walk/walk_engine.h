// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief The primal active-set loop for the QP
///        min g^T x + 1/2 x^T H x  s.t.  Ae x = be, Ai x <= bi, l <= x <= u.
///
/// H need not be positive semidefinite; sections 4b and 4c add what an
/// INDEFINITE H needs on top of the ordinary convex loop, and both are inert on
/// a convex one. The numerics live below this file -- the working set, the
/// regularized bound-eliminated KKT assembly, the sparse factorization and the
/// equality-QP solve with iterative refinement. This file is the loop that walks
/// between working sets.
/// @see docs/notes/2026-09-header-prose-archive.md §walk_engine.h
//
// --- Loop contract ---
//
// 0. CROSSED BOUNDS. lower(i) > upper(i) + feas_tol is an empty box: verdict
//    kInfeasible immediately, x = the clamped start point, multipliers zero.
//    Checked here rather than in QpProblem::validate() because a caller may
//    legitimately hand this engine an empty box as a normal runtime outcome.
//
// 1. START POINT. Cold: x = clamp(0, l, u). Warm: clamp(seed.x, l, u) plus
//    seed.bound_state/seed.ineq_active as the initial working set. l(i) == u(i)
//    is kFixed and never leaves. A variable merely sitting at a bound is NOT
//    pinned at start -- the ratio test pins it the first time it blocks.
//
//    General inequalities violated at the start enter via a SHIFTED-CONSTRAINT
//    HOMOTOPY rather than a phase-1 LP: shift(j) = max(0, Ai_j x - bi_j), and
//    every row with shift(j) > 0 joins the working set. The EQP always solves
//    against the TRUE rhs, so a shifted row's shift decays with the step. Shifts
//    are recomputed from x every step and clamped to zero below a scale-aware
//    tolerance. A working row whose shift is still positive is EXEMPT from step
//    2's drop rule.
//
// 2. EQP CANDIDATE + DROP RULE. Each iteration solves the EQP on the current
//    working set. If p = x* - x is negligible, x is a KKT point of the working
//    set and the multipliers decide: a working inequality needs
//    lambda_i >= -opt_tol, a variable at its lower bound needs z >= -opt_tol
//    (upper: z <= opt_tol), and kFixed variables are unconstrained. No violation
//    gives kOptimal; otherwise the MOST NEGATIVE multiplier leaves (Dantzig),
//    ties broken by largest angle then lowest index.
//
//    TR-pinned stationarity caveat (section 6). z is priced and consulted
//    internally the same way at every index, but the z REPORTED in QpSolution is
//    forced to 0 at a TR-pinned index, so there the reported quantities do not
//    satisfy stationarity. Read tr_active, not z or bound_state, for TR status.
//
// 3. RATIO TEST. Step along p: alpha = min(1, min_j ratio_j), stopping at the
//    first non-working inequality or bound that blocks; that constraint joins
//    the working set. A ratio landing at 1 within kEngineStepTieTol blocks too.
//
//    Known labeling divergence. A variable already sitting on its bound with
//    p(i) == 0 is never pinned, so it is reported kFree/z == 0 where a dense
//    oracle reports kAtLower/kAtUpper with a zero multiplier. x, the objective
//    and the duals agree; only the LABEL differs. A caller needing activity by
//    geometry must test the residual itself.
//
// 4. Working-set update. Under ws_algebra == kRefactorize every working-set
//    change is followed by a fresh assemble_kkt() + factorize_checked().
//
//    BORDER MODE (kSchurBorder, the DEFAULT) leaves the loop unchanged and swaps
//    only the linear algebra: one full-variable K0 is factorized from the seed
//    working set, and every later change becomes a GMSW border over that fixed
//    factorization. K0 is rebuilt -- clearing the border stack -- when
//    SchurComplement::needs_refactorization() trips or K0's own factorization
//    needed a perturbed pivot; iterations where a rebuild cannot help fall back
//    to the elimination path.
//
//    THE LATCH AND ITS REASON. Where a rebuild cannot help -- every
//    live border a pin over K0's own rows -- the walk LATCHES onto the
//    elimination path, and records why: kCap (more pins than schur_cap; no
//    stack can carry them) or C's own conditioning or singularity with the pins
//    under the cap. A cap latch releases when the pin count is back under the
//    cap, as before. A conditioning latch is NOT re-tested at every pass. One
//    taken on a stack the walk had only UPDATED is first verified on a rebuilt
//    one at the next entry (an updated C carries its border order and drop/add
//    arithmetic, and its condition estimate can sit past the limit where the
//    rebuilt C's does not). One taken on a REBUILT stack
//    releases when K0's working rows differ from those it latched on (another
//    K0, another C); when a CULPRIT pin leaves the working set -- one C's
//    near-null or dominant direction has weight on (an eigenvector supported
//    on pins that all stay is an eigenvector of the reduced C; at
//    kLatchCulpritFrac the argument is a heuristic, a miss bounded by the mild
//    rule and kLatchChangedEntries); at ANY change of the pin set when the C it
//    latched on was only MILDLY past its limit (the condition ESTIMATE is not
//    the eigenvalue ratio, and an ARRIVAL can cure even an indefinite C, by
//    interlacing: near the limit, every change is re-tested, as before); or
//    after kLatchChangedEntries entries on a working set other than the one it
//    latched on. A severe latch therefore holds through arrivals and through
//    departures of pins neither extreme direction lives on. It chooses the
//    algebra alone: both certify the same way, but they round differently, so
//    the choice is visible in the walk's trajectory. Counted border_latches_cap,
//    border_latches_conditioning, border_latch_releases, border_latch_holds.
//
//    THE BORDERED ANSWER'S CERTIFICATE (independent_working_set;
//    bordered_eqp.h states it), from an iterate that meets its equality rows: a
//    pass whose bordered refinement stops above its own target takes the
//    eliminated twin for that pass (border_uncertified_fallbacks); an answer
//    whose step is undecided at the zero-motion scale is refined past the
//    footprint while the refinement contracts. With the option off nothing
//    changes.
//
//    The two modes are OBSERVATIONALLY EQUIVALENT for a CONVEX H, with the
//    refactorize path as the oracle. They are NOT equivalent for an indefinite
//    H: the bound-eliminated K and the full-variable K0 can have different
//    inertia, so the two modes can reach different working sets and statuses.
//
//    COUNTER SEMANTICS (relied on downstream). minor_iters increments exactly
//    ONCE per major iteration. Under kRefactorize, factorizations counts
//    solve_eqp calls (one per major iteration, except the empty-reduced-system
//    short-circuit) and schur_updates stays 0. Under kSchurBorder,
//    factorizations counts K0 factorizations plus elimination-path fallbacks,
//    and schur_updates counts individual add_border/drop_border calls including
//    re-adds after a rebuild, but not the rebuild's own clear. ON EITHER MODE
//    the verdict-site face refinement's ELIMINATED twin charges one
//    factorization and one symbolic_analyses when its working-set guard MISSES;
//    a guard HIT charges neither, and a solve that never dead-ends charges
//    neither. 4c's ride costs one minor_iter like any other step; 4b's repair
//    costs one EXTRA minor_iter plus, per pin or release it probes, one
//    schur_update or one factorization.
//
//    Hot-start reuse (border mode only). border_ is an ENGINE-INSTANCE member,
//    so a warm re-solve on the same QpEngine can skip K0's assembly and
//    factorization when FIVE conditions all hold at the seed working set,
//    checked once before the loop's first iteration:
//      (a)/(c) H/Ae/Ai's structural pattern AND values are byte-identical to the
//          previous trustworthy solve. K0's values depend on H/Ae/Ai and the
//          EFFECTIVE (primal_delta, dual_mu) -- never on g/be/bi.
//      (d) that effective pair is identical to the previous trustworthy solve's.
//          tr_radius is NOT part of the key: bounds never enter K0.
//      (b) the seed working set equals the EXIT working set of that same solve.
//      (e) border_'s factor's own live (session_id, epoch) identity equals the
//          pair THIS engine last saw as trustworthy, AND the factor's numerics
//          are usable (inertia().state == kObserved).
//
//    (b) IS ONLY APPROXIMATE, AND THAT IS SAFE: refresh_shifts() can add a row
//    after the last sync_borders() call, so the recorded exit set can understate
//    the true one. What makes reuse safe is that sync_borders() is an
//    UNCONDITIONAL, FULL reconciliation run on EVERY iteration of EVERY solve --
//    the fast path skips rebuild_k0's assembly and factorization, never
//    sync_borders().
//
//    All five conditions are NECESSARY but NOT SUFFICIENT for
//    `factorizations == 0`: border_candidate's own checks can still force a
//    rebuild. Callers must not assert that count unconditionally on a warm
//    re-solve.
//
//    INVALIDATION POLICY. border_'s cache is committed ONLY on a clean kOptimal
//    exit, and is pessimistically cleared at the top of every solve() call
//    before anything else runs, qp.validate() included. Every other exit, and
//    any exception thrown mid-solve, leaves the cache invalidated.
//
//    THREAD SAFETY. QpEngine is NOT thread-safe for concurrent solve() calls on
//    one instance. "One QpEngine per thread" is not the whole rule either: two
//    DIFFERENT engines can share one BorderState if one adopts a hot handle the
//    other produced. SEQUENTIAL hand-off is safe -- the session/epoch identity
//    detects a producer that mutated the object again and degrades to kWarm.
//    CONCURRENT use of a shared BorderState is UNDEFINED.
//
// 4b. Inertia gate and temporary-vertex start repair (indefinite H).
//
//    For an indefinite H the regularized KKT system is still nonsingular but its
//    answer can be a saddle or a maximizer the loop would certify kOptimal. The
//    signature is the KKT matrix's INERTIA: where the reduced Hessian is
//    positive definite on the null space of the working constraints,
//    [H+delta*I A^T; A -mu*I] has inertia exactly (#variables, #constraint rows,
//    0) -- unconditional for a convex H, which is why the gate is a no-op there.
//    The gate must read the BORDERED system's inertia, never K0's numbers
//    against a fixed expectation.
//
//    Perturbed pivots are not A Pass and not A REPAIR TRIGGER: on an exactly
//    singular matrix the backend fabricates a pivot sign and reports an inertia
//    indistinguishable from the nonsingular case. detail::InertiaVerdict has
//    three verdicts: kOk (trustworthy and matching), kSuspect (inertia UNKNOWN
//    -- never a pass, and never evidence that a repair is needed), and kWrong
//    (trustworthy and DISAGREEING -- the working set is second-order
//    inconsistent, which at solve start triggers repair_temporary_vertex).
//
//    Second-order certification (step 5's classification). When the loop reaches
//    a point it can neither improve nor drop from and the verdict for the system
//    just solved is a TRUSTED kWrong, the point is reported kNumericalError
//    rather than kOptimal, multipliers cleared. Only kWrong triggers this.
//
//    ZERO-MULTIPLIER PROBE. The gate tests the null space of the FULL active
//    labeling, so negative curvature excluded only by a WEAKLY ACTIVE constraint
//    stays hidden. probe_zero_multiplier_drops runs at the would-be-kOptimal
//    exit and tentatively drops each such member, most-recently-added first,
//    re-running the gate; a kWrong makes the drop real and RESUMES the loop.
//    THREE KNOWN GAPS remain. (a) One at a time: negative curvature that needs two
//    members released together is not seen. (b) A member whose drop was made real
//    is exempt from the probe for the rest of the solve, and the post-probe
//    restart below can pin a dropped bound back at an unmoved x; the loop can then
//    certify that point without probing the bound again, so a SINGLE weakly active
//    constraint can be missed as well. (c) A member is probed only where its computed
//    multiplier is at most optimality_tol, absolute and in the row's own units. Rounding
//    can put a multiplier that is exactly zero above that, and above the terminal
//    certificate's weak tolerance too; the member is then neither probed nor counted.
//
//    Suspect-stall gate. When the verdict for the system the FINAL iterate was
//    solved from is kSuspect, kOptimal may be certified only after an explicit
//    free-block stationarity check on the QP model, which is NaN-aware and
//    applies a SCALED rather than absolute opt_tol. It runs AFTER the
//    zero-multiplier probe and independently of it. On failure primal_delta is
//    escalated one decade, the border state is discarded and the iteration
//    resumes; the ladder is bounded and reports kNumericalError when exhausted.
//    Never kOptimal off a stalled suspect loop, and never a hang. CAVEAT (known,
//    unmeasured): refresh_shifts() between the pricing and the check can add
//    rows with lambda_i == 0 and inflate the residual on a point that is in fact
//    stationary -- a spurious escalation bounded by the ladder, not a wrong
//    answer.
//
//    POST-PROBE RESTART. A probe-driven drop leaves 4c's ride nothing to arm
//    off, so the temporary-vertex repair is spent ONCE per solve at the
//    certification branch's trusted-kWrong arm instead.
//
// 4c. Negative-curvature rides after a drop (indefinite H).
//
//    Section 4b makes an indefinite START safe; this makes an indefinite DROP
//    safe. By Cauchy interlacing a drop is the ONLY way negative curvature can
//    reappear once a working set is second-order consistent, and the curvature
//    of the ordinary EQP step already IS the test, with no extra solve: with
//    sigma the Schur complement of the released row, p'Hp has the SIGN of sigma.
//    When sigma < 0 the step points back into the just-released constraint, the
//    ratio test answers alpha = 0, and without this section the loop cycles.
//
//    THE CHECK. On the iteration after a drop, and only there, the Rayleigh
//    quotient p'Hp/p'p is compared against
//    curvature_tol = kCurvatureTolFactor * hessian_scale(qp). Above it the
//    ordinary EQP step is taken; at or below it the loop RIDES -- the admissible
//    sign of p, the ratio test with its unit cap DISABLED, and a step to the
//    nearest blocking constraint. A negligible p is excluded first. NO BLOCKER
//    gives kNumericalError with multipliers cleared, reported immediately from
//    inside the loop.
//
//    ARMING IS ONE-SHOT: the drop record is consumed on the very next iteration
//    whether the ride fires, is refused, or is never reached -- except where THE
//    DECLINED RIDE below re-arms it. THIS SECTION IS VACUOUS for a probe-driven
//    drop, which 4b's Post-PROBE restart intercepts. 4c's no-blocker branch and
//    4b's certification branch are mutually exclusive by construction and report
//    the same status.
//
//    THE DECLINED RIDE. A drop onto a negative-curvature face never falls
//    through to a step that re-enters the released constraint. With
//    independent_working_set, per refusal:
//    (iii) The ride's first blocker tests DEPENDENT on the pass's factor: it
//        takes the add site's rule (Degeneracy) along the ride direction,
//        uncapped -- the exchange (ExchangePick), else the certificate, the
//        pass-over (the next blocker takes the same rule) or the end. After an
//        exchange the ride is RE-ARMED and re-taken on the exchanged set (same
//        null space, fresh factor); an independent blocker reached by pass-over
//        is a ride step. Finite: a ride step that moves strictly decreases f;
//        at one point an exchange releases only a member that did not enter
//        there (the lock) and marks the blocker entered, so at most |W| per
//        point, inside the zero-motion cap.
//    (ii) ride_sign's veto (flat slope, or descent against leaving): the drop
//        is UNDONE -- the released constraint re-enters at this point,
//        drop-exempt under the zero-motion re-entry rule -- never the ordinary
//        step. At a stationary point of an independent set g'p = z_s * (leaving
//        rate of p) EXACTLY, so descent and leaving agree there; they disagree
//        only by the point's own first-order residual along p, which is what
//        THE FLAT FACE below reads the veto as. ride_sign_vetoes counts every
//        firing.
//    (i) The null-space veto (p off the retained set's null space): the
//        ordinary step only when p leaves the released constraint
//        (dropped_directional(p) < -tol, ride_sign's tolerance); else undone
//        as in (ii). No reduced-curvature re-read is made.
//    Counted: dep_ride_blockers, ride_exchanges, ride_declines_fallthrough_blocked,
//    ride_sign_vetoes.
//    With the option off, (i) and (ii) fall through to the ordinary step and
//    (iii) cannot arise.
//
//    THE FLAT FACE (independent_working_set). On a face with NO curvature the
//    post-drop quotient is 0 and the gate fires (hessian_scale floors at 1, so
//    curvature_tol is a positive floor and not 0): the direction is a RAY and
//    the ride along it is the problem's own answer. What stops a ride there is
//    ride_sign, so ride_sign carries the rule.
//    At a stationary point of an INDEPENDENT retained set the slope along p is
//    also readable from the drop's own multiplier,
//        s = violation * dropped_directional(p),
//    which IS g'p in exact arithmetic on every member kind: the Dantzig
//    violation is -lambda_s on a row, -z_s at a LOWER bound and +z_s at an
//    UPPER one, dropped_directional carries the matching sign, and every
//    retained row is orthogonal to p, so that one product is the whole of g'p.
//    The two differ by rho'p, rho being the point's own first-order residual
//    (the regularized EQP's, as its one unregularized refinement step leaves
//    it), and on a flat face rho'p can be the LARGER term and of the opposite
//    sign.
//    RULE: the MEASURED g'p is the exact directional derivative of the
//    objective, so it decides the sign WHENEVER IT RESOLVES above ride_sign's
//    slope tolerance; s decides only below that resolution, where the measured
//    slope says nothing (ride_predicted_signs counts those). DESCENT INVARIANT:
//    no ride ever ascends a slope the arithmetic can read --
//    sign * g'p <= kEngineDenomTol * ||g|| * ||p|| on every ride taken, by
//    construction, hence f does not rise by more than alpha times that.
//    The predicted sign IS the leaving sign by construction (violation > 0 at
//    every drop, so s < 0 iff p leaves the released constraint), so where s
//    decides, (ii)'s feasibility half cannot veto it.
//    A drop undone on ride_sign's veto is marked kPtNoise -- it does not count
//    toward zero-motion exhaustion at this point -- but ONLY when it is a NOISE
//    drop: |s| at or below the resolution of the slope it was meant to predict,
//    which is the larger of the dot product's own floor and |g'p - s|, the
//    residual the two slopes disclose (ride_drop_is_noise; no extra solve).
//    Testing |s| against an ABSOLUTE floor instead would read a resolving
//    multiplier on a p that barely leaves the constraint as noise; testing it
//    against the residual along the SAME p does not. pt_clear retires the mark
//    as soon as the iterate moves.
//    Note that a sign veto and a noise drop coincide under this rule: a veto
//    needs the two slopes to disagree or neither to resolve, and a disagreement
//    forces |s| < |g'p - s| by that same identity.
//
//    THE FLOOR IS NOT A COINCIDENCE-FREE ZONE. "s decides only below the
//    measured slope's resolution" is inert on the faces this rule exists for --
//    where rho'p dominates, the measured slope is far ABOVE the tolerance, not
//    below it. It is not impossible: g'p = s + rho'p cancelling to within
//    kEngineDenomTol * ||g|| * ||p|| is a coincidence of measure ~tol/|s|, not
//    something double precision forbids. It was simply measured never to happen
//    on the corpus -- see
//    docs/notes/data/2026-09-m7-w2-nc2-flat-face/REPORT.md.
//
//    THE EQUALITY DRIFT (independent_working_set). A regularized EQP answer can
//    miss its OWN equality rows, and a ratio-test step toward such an answer
//    leaves the iterate off rows it had already met. The iterate's invariant -- no equality
//    row carries a STRUCTURAL violation, the terminal classifier's own test
//    (violation_is_structural, row by row, on this pass's multipliers) -- is
//    therefore CHECKED at every pass once the walk has met the rows (a start
//    point need not), and a miss is COUNTED (eq_drift_violations). Stated in the
//    classifier's currency and not one digit tighter: a residual section 5 would
//    not call a violation is not a drift either. NOTHING re-projects the
//    iterate: the repair belongs where the miss is made, in the regularized
//    solve, and the walk-side forms that were implemented and measured are in
//    docs/notes/data/2026-09-m7-w2-nc2-flat-face/REPORT.md.
//
//    For STRICTLY CONVEX H the ride branch is UNREACHABLE and the engine is
//    bit-for-bit unchanged. For PSD-SINGULAR H it IS reachable and behaviour is
//    NOT identical to the capped path: the ride takes the uncapped ratio while
//    the ordinary path clamps at alpha = 1. That is intended.
//
//    FINITENESS. A ride that MOVES decreases f strictly (the descent invariant
//    above with alpha > 0), so it needs no anti-cycling rule. A ride whose
//    uncapped ratio test answers a step within step_tol moves NOTHING and is
//    the ZERO-MOTION EVENT it looks like: the point memory is not cleared and
//    the ride's blocker is admitted through it -- the ordinary add path's own
//    two rules -- so the release/re-entry cap 2(n + mi) bounds a
//    drop -> zero-length ride -> drop cycle.
//
//    THE SADDLE EXIT (independent_working_set). At the certification branch's
//    trusted-kWrong arm (4b; after R-C''s re-read and the post-probe restart) the
//    point is a stationary point of an INDEFINITE face, however the face was
//    reached -- an add as well as a drop. Before the kNumericalError exit the
//    face is searched for a direction of negative curvature: ONE factorization
//    of the current face at dual_mu = 0 (the bound-eliminated K R-C' reads), and
//    detail::face_negative_curvature on it -- Lanczos on the inverse reduced
//    Hessian through that factor (papers: Forsgren, Gill & Murray 1991; Gill,
//    Murray, Saunders & Wright 1991). A direction is used only when VERIFIED:
//    d'Hd <= -curvature_tol * d'd on H itself, and d in the working set's null
//    space (ride_stays_in_working_set). SIGN: the descent sign when g'd resolves;
//    on a flat slope (the stationary point's own case, where both signs descend)
//    the sign with the larger decrease to its first blocker, a tie preferring the
//    sign that leaves the constraint the previous pass released -- and a ride
//    that would re-enter that constraint at zero length is not a direction (it
//    undoes the drop: the zero-multiplier probe's, whose point would then be
//    re-certified); the same for a zero-length re-entry of ANY probe-exempt member
//    or any member the point memory holds released at this point (two such rides
//    would otherwise re-certify the saddle through a degenerate vertex). Then it
//    is ridden as 4c's ride is: the uncapped ratio test to the first blocker; an independent
//    blocker joins; a dependent one takes the add site's rule along d (THE
//    DECLINED RIDE (iii)) on that same mu-free factor, and nothing is re-armed;
//    no blocker is kNumericalError (unbounded along d, multipliers cleared). No
//    verified direction: the kNumericalError exit stands. NOTHING IS CERTIFIED
//    HERE -- every later exit is the ordinary walk's, its inertia gate included.
//    DESCENT: f(x + alpha d) - f(x) = alpha g'd + alpha^2 d'Hd / 2 with
//    d'Hd < 0 and g'd at most its own resolution (kEngineDenomTol ||g|| ||d||):
//    no ride ascends a slope the arithmetic can read, and the curvature term
//    makes it a decrease for every alpha above 2 g'd / |d'Hd|, a rounding-sized
//    threshold. THE SHIFTED SEARCH: a face with a cluster of
//    zero-curvature directions factors with perturbed pivots there and the
//    inverse operator sees only them, so a search that finds nothing is repeated
//    once on the face shifted by kSaddleShiftFactor * hessian_scale ON TOP of the
//    primal_delta in force (a local factor, always genuinely shifted; the add site keeps reading
//    the unshifted one); its direction is verified on H as above, and it certifies nothing.
//    BOUNDED: one search per dead end (at most two factorizations, at most
//    kSaddleLanczosSteps operator applications each); a ride that moves decreases f
//    strictly; a zero-length one is a zero-motion event (the point memory kept,
//    its blocker admitted through it), inside the zero-motion cap; all of it
//    inside the minor cap. Counted: saddle_exits, saddle_exit_misses,
//    saddle_direction_solves, saddle_shifted_searches, saddle_shifted_directions.
//    With the option off the exit is unchanged.
//
//    THE CONVEX CERTIFICATE (independent_working_set). Taken at the
//    same arm, after R-C''s re-read and after the post-probe restart (an armed
//    restart is spent first, as before; a failed one falls through to this), in
//    place of the saddle search:
//    when every stored entry of H is exactly 0 off the diagonal and >= 0 on it
//    (detail::hessian_is_nonneg_diagonal; an LP is H == 0) or the caller asserts
//    it (QpOptions::hessian_known_convex, default false), H is PSD on all of
//    R^n, so every K the walk factorizes, [H_F + delta I, A'; A, -mu I], is
//    quasi-definite and its TRUE inertia IS the expectation: a trusted kWrong
//    read is a misread (a flat face's delta-sized null-space pivots signed by
//    rounding), not a saddle -- and the saddle exit could only miss there (no
//    d'Hd < 0 exists, in exact or floating-point arithmetic). If the free block
//    is stationary in the suspect-stall gate's own opt_tol currency, the read is
//    replaced by kSuspect and the point goes to the would-be-kOptimal branch --
//    the ordinary walk's tests, unchanged: the zero-motion exhaustion test, the
//    suspect-stall gate (which the precondition passes, so the escalation
//    ladder is never entered from here), the terminal polish, the certificate's
//    bound half. Not stationary: the kNumericalError exit stands, as before.
//    The zero-multiplier PROBE is skipped on this path: on a convex QP no
//    weakly active constraint can hide negative curvature, and its inertia
//    reads are the same misreads. SOUNDNESS: for a convex QP a first-order
//    point is a global minimizer; nothing is certified on the exemption of a
//    probe or of the point memory alone -- the exhaustion test still reads
//    every exempted multiplier. A face with no verified negative curvature that
//    is NOT provably PSD this way stays on the saddle exit's path (a miss is
//    kNumericalError), and a true saddle never qualifies (a nonnegative
//    diagonal H has no negative curvature anywhere). The only outcomes it can
//    change are the ones that were kNumericalError at this exit. Counted:
//    convex_certificates. With the option off nothing changes.
//
//    THE ASCENT GUARD (independent_working_set). Interlacing makes a drop
//    the only way INTO an indefinite face, but nothing makes a ride's add the way
//    OUT: on the reduced space of W - s + r the Hessian is A + (gamma/beta^2) c c'
//    (A the PD reduced Hessian of W, gamma = p'Hp < 0, beta = a_r'p, c = Z_W'a_r), which
//    can stay indefinite. The next pass follows no drop, the curvature gate is
//    unarmed, and the EQP step heads for the face's stationary point -- a saddle.
//    With p'(H + delta I)p = -(Hx + g)'p on the face, a slope s > 0 gives
//    f(x + alpha p) - f(x) = s (alpha - alpha^2/2) - delta alpha^2 |p|^2 / 2, positive
//    at every alpha in (0, 1] once s > delta |p|^2: an ascent (BRITGAS: s = 0.181,
//    delta |p|^2 = 8e-8), and a dependent blocker then exchanges
//    without changing the face, so it repeats (BRITGAS's elastic qp1 cycled so to
//    its minor cap). RULE: on any pass about to take the ordinary step (no ride
//    pending), when s > kEngineDenomTol ||Hx + g|| ||p||, p'Hp <= -curvature_tol p'p
//    (VERIFIED negative curvature, the saddle exit's test), p holds the working set
//    (ride_stays_in_working_set), x meets every equality and working row within
//    row_tolerance (iterate_meets_working_face: no row-restoring part, which a
//    phase-1 step may legitimately pay for in f), and the capped step along p or the
//    ride along -p would move x (a pass where both are zero-length is a degenerate
//    pivot, not an ascent, and keeps the ordinary add: measured, guard rides at such
//    vertices only re-ordered the pivots and sent a Debug walk to a blocker
//    termination), the walk rides -p instead -- a
//    direction of negative curvature taken with its descent sign to the nearest
//    blocking constraint (Gill, Murray, Saunders & Wright 1991; Fletcher, Practical
//    Methods of Optimization, ch. 10), never the indefinite face's stationary point.
//    It is ridden as the saddle exit's d: the uncapped ratio test; an independent
//    blocker joins; a dependent one takes the add site's rule along -p and nothing
//    is re-armed (not counted in dep_ride_blockers / ride_exchanges, which stay 4c's
//    and the exit's); no blocker is kNumericalError. DESCENT: g'(-p) = -s < 0 and
//    p'Hp < 0, so f falls strictly for every alpha > 0 -- a ride that moves cannot
//    cycle, a zero-length one is a zero-motion event inside the zero-motion cap.
//    Counted: ascent_rides. With the option off nothing changes.
//    THE REGULARIZATION FOOTPRINT (a stopgap until dual centring removes the footprint at its
//    source). On a nearly dependent working set the refined dual_mu-regularized step p leaves rows
//    the iterate meets (A_W p of order mu lambda_W), so the null-space test above declines. RULE,
//    for such a p (its pins hold exactly: both EQP producers write a pinned entry at its bound and
//    x sits on every pin), with the guard's slope, verified-curvature and on-rows tests met,
//    dual_mu > 0, and a verdict that is not kSuspect:
//    - trusted kWrong (an indefinite face): -p is ridden as above when its first blocker exists,
//      the ride moves, and the landing point keeps every working row within
//      detail::footprint_rows_within_budget; a ride whose add site passes blockers over is
//      checked again at the point it lands on, and outside the budget the pass is solved again
//      without the ride. Else one dual_mu rung (kDualRegDecreaseFactor, at most
//      kMaxFootprintRungs per solve, the factor state discarded) and the pass is solved again -- a
//      rung whose face then reads kSuspect (below the backend's static-pivot floor) is reverted
//      once and ends footprint rungs for the solve; with the rungs spent or ended the ordinary step
//      stands, counted. A pass where neither the ride nor the ordinary step moves is a degenerate
//      pivot: the ordinary add. DESCENT: s > 0 and p'Hp < 0, so f(x - alpha p) < f(x) for every
//      alpha > 0.
//    - kOk: nothing is taken. When the penalty merit M = f + |A_W x - b_W|^2 / (2 mu) rises along
//      p (detail::footprint_merit_slope beyond its resolution) the ordinary step stands, counted.
//    A pass solved again without moving hands the next pass its drop record and its standstill,
//    stagnation and gray-hold state.
//    Counted: ascent_footprint_rides (also ascent_rides), ascent_footprint_rungs,
//    ascent_footprint_rung_reverts,
//    ascent_footprint_ride_refusals, ascent_footprint_declines.
//
// 5. TERMINATION. The loop reaches a KKT point of its working set with nothing
//    left to drop, and classifies it.
//
//    THE CERTIFICATE'S SIGN HALF. After the polish and beside
//    the bound half, the EXPORTED multipliers are read once more:
//    dual_signs_hold(worst_wrong_sign(pins, every working row), the stationarity
//    scale) -- opt_tol * scale, the KKT-point test's own relative tolerance; a NaN
//    refuses. A refusal is kNumericalError (certificate_sign_refusals). The drop
//    rule's own sign test is not enough: it exempts re-entered members, and the
//    polish re-prices the face mu-free after it, where a regularized multiplier's
//    sign can flip. The scale includes ||Ai'lambda_i||, so a row with a very large
//    ||a_j|| widens its own tolerance.
//    THE INCUMBENT FALLBACK: an ADOPTED polish that fails the sign half, or the
//    bound half (its acceptance reads the worst of rows and bounds together, so it
//    can trade one for the other), is undone (x and all multipliers restored to
//    their pre-polish values; terminal_polish_sign_reverts / _bound_reverts) and
//    both halves are read on the incumbent;
//    kOptimal only if both hold there, else kNumericalError.
//
//    THE CERTIFICATE'S DATA HALF: READING FUNCTIONS ONLY; NOT ENFORCED (its enforcing
//    gate was withdrawn before release; its counter was removed in 0.2.0), and the
//    certified exit ends after the row contract (QpEngine::terminal_certificate_gate).
//    It is read, non-enforcing, by the stationarity-witness reading
//    (detail/qp/walk/stationarity_witness.h). As designed (and as the reading reads it):
//    on the point and multipliers about to be exported,
//    detail::certificate_reading from the QP's own data -- no regularization footprint
//    in it -- would show rows <= kCertificateGateRowFactor * feas_tol, each row's
//    complementarity product over its own LOCAL dual scale <= kCertificateGateComplFactor *
//    feas_tol (rows relative to their own scales; CertificateReading states both), the
//    free-block stationarity residual beyond rounding <= kCertificateGateStationarityFactor *
//    opt_tol (relative to its scale), every working row and pinned bound whose multiplier
//    is not rounding-zero within kCertificateGateSlackFactor * feas_tol of its bound
//    and no nonzero multiplier off the working set;
//    a NaN or a non-finite exported vector refuses. Were it enforced, a refusal would be
//    kNumericalError: the point is a KKT point of the REGULARIZED face, not of the QP.
//    WHY IT WAS DESIGNED: every earlier row test (row_tolerance, the structural margin, the gray
//    contract) excuses min(dual_mu*|lambda|, kInfeasibilityAbsorbTol) per row, and
//    with |lambda| ~ 1e5 that excuse is the 1e-6 cap -- a working set that is itself
//    inconsistent at 7e-8 was certified at f 0.015 off the optimum (DALLASM qp7
//    under a prototype dual centring: rows 72.9x feas_tol; the
//    unregularized EQP of the final working set reproduces the false point, so no
//    face re-solve can catch it). The data half removes the excuse from the
//    certificate only; the walk's own tests keep it.
//
//    HOW A PASS IS RECOGNISED AS A KKT POINT OF ITS WORKING SET -- the free-block STATIONARITY
//    RESIDUAL, in the engine's own opt_tol currency, AND the rows:
//        free_block_stationarity(x, price's multipliers) <= opt_tol * its scale
//      AND no row or bound carries a STRUCTURAL violation
//    which are the same two tests this classification itself decides kOptimal
//    on, asked one branch earlier so the loop can recognise the point it is
//    standing on. The zero-motion reading ||p||inf <= step_tol is kept, ahead of
//    it, as the observation it always was -- the EQP answer IS this iterate, so
//    snapping onto it is free -- and it alone may no longer certify convergence.
//    WHY: since the proximal centring the EQP is centred at the iterate (eqp_solve.h), so p is the
//    STEP and on a flat face p = -(1/delta) P_Z (H x + g); delta*||p||, not
//    ||p||, is the reduced gradient's size. A reduced gradient of 1e-17 makes a
//    step of 2.8e-09 against a step_tol of 1e-09, and 300 consecutive full steps
//    were measured around a point whose rows were met to 5e-14 and whose
//    stationarity residual was 1.6e-15 -- a converged point the old test could
//    not see. The stationary branch does NOT snap x onto the EQP
//    point: nothing has run a ratio test on a step of that size.
//
//    THE RUNAWAY GUARD IS ASKED ON EVERY MOVING PASS, not only here, and
//    in the ITERATE's currency: `is_runaway`, this section's own predicate,
//    unchanged, at the head of the ordinary path. That is what the proximal
//    centring makes necessary -- the ridge's answer is now re-proposed from every
//    point it reaches instead of vanishing at its fixed point, so the cap would
//    be burned rather than the artifact reported. A SECOND guard in the STEP's
//    currency was built, MEASURED and REMOVED: at the scale the three runaway
//    fixtures need it fired on 10 HS cells that are not runaways and cost HS10
//    and HS27, so the iterate and the ridge scale are the only currencies the
//    guard is asked in (eqp_solve.h says the same, and says why ||p|| cannot
//    carry it).
//
//    A pass whose EQP answer is REFUSED -- by the EQP-site residual check
//    (eqp_solve.h) or by the step's ROW-DRIFT CHECK
//    (eqp_answer_drifts_off_met_rows) -- or that is not finite takes 4b's
//    SUSPECT-STALL ESCALATION instead of a step: one decade of primal_delta per
//    rung, the border state discarded, at most kMaxSuspectEscalations rungs.
//
//    THE RULE FOR A REFUSED ANSWER (the other sites point here): no
//    step is taken toward a refused answer WHILE THE LADDER HAS RUNGS; an
//    EXHAUSTED ladder is ADVISORY for BOTH refusals -- the walk steps and this
//    section's TERMINAL SITE decides, because exhaustion says the residual is
//    IRREDUCIBLE (what an inconsistent row set looks like) rather than
//    untrustworthy, and the certificate is a claim about the point the walk stops
//    at and never about the refused pass -- and only a NON-FINITE answer, or one
//    computed through a dense shifted factor and refused by its backward-error
//    gate (no verified step exists; dense_shifted_terminations), is TERMINAL
//    (kNumericalError at the finite iterate the walk stands on). A correct
//    shifted factorization's answer passes that gate (eta <= sigma / ||D K D||,
//    kkt_factor.h), so on an inconsistent row set the shifted answer is refused
//    by the residual check only, and after the exhausted ladder the walk steps on
//    it and the terminal site classifies -- as on the platform arm;
//    dense_shifted_terminations counts broken shifted factors.
//    MEASURED both ways: the terminal form cost an inconsistent pair its
//    certified kInfeasible, and classifying AT the refused pass produced 16 false
//    census certificates. `eqp_residual_refusals` and `eqp_row_drift_refusals`
//    carry the reason.
//
//    The classification:
//      - if any inequality or equality row carries a STRUCTURAL violation (both
//        blocks are checked; the shift machinery only watches inequalities):
//        kInfeasible iff verify_terminal_farkas VERIFIES a Farkas certificate
//        for the QP (terminal_farkas_certificates), else kNumericalError
//        (certificate_row_refusals) -- the violation is evidence, not a proof:
//        a consistent ill-conditioned row block leaves a dual_mu footprint above
//        the absorb cap, and a rank-deficient working set can end with
//        non-working rows violated.
//      - kNumericalError if the point is feasible but some free component
//        unbounded on the side it grew toward exceeds
//        detail::unbounded_artifact_scale() -- the answer is the regularization
//        talking, not an optimum.
//      - kNumericalError if the inertia gate's verdict for the system just
//        solved is a TRUSTED kWrong. ONE ESCAPE: 4b's Post-PROBE restart.
//      - otherwise the Zero-multiplier PROBE gets a veto: a trusted kWrong there
//        makes the drop real and RESUMES the loop without assigning a status.
//      - kOptimal otherwise, but only if x meets its own box: a bound, read as
//        the row e_i under the rows' structural test, violated gives
//        kNumericalError (certificate_bound_refusals) -- never kInfeasible: x off
//        its box is a pass-over leak of the walk's own, the box alone is feasible,
//        and an infeasible QP is the verified Farkas certificate's to prove.
//    kIterationLimit once eff_max_iter major iterations have been spent. A fourth
//    kNumericalError exit bypasses this classification: 4c's ride, no blocker.
//
//    ORDERING IS LOAD-BEARING: the drop rule is consulted BEFORE infeasibility
//    may be declared, because a bound pinned by the ratio test commonly blocks a
//    shift from closing.
//
//    ON kInfeasible/kNumericalError the returned x is the FINAL ITERATE the loop
//    stopped at -- no argmin is kept -- and multipliers are CLEARED on both.
//
//    TRUSTWORTHY RANGE, both directions, known and accepted:
//    (i) FALSE kInfeasible on a feasible row whose residual at the classified
//        point still clears the margin. Covered by the verdict-site face
//        refinement, then the terminal mu-free refinement, then the Farkas
//        gate: an unrefinable residual with no verified certificate ends
//        kNumericalError, never kInfeasible. The option-off arm
//        (independent_working_set = false) has no mu-free refinement: the
//        band goes face refinement -> Farkas certificate / kNumericalError.
//    (ii) FALSE kOptimal where a genuine contradiction's gap hides beneath the
//        margin, kInfeasibilityMarginFactor * row_tolerance -- at most
//        kInfeasibilityMarginFactor * max(feas_tol, kInfeasibilityAbsorbTol) in
//        row units, whatever |lambda| is. Beneath the classifier's resolution
//        by construction (docs/notes/data/2026-11-m8-walk-cap/).
//    (iii) FALSE kNumericalError where a free variable's TRUE optimum lies
//        beyond unbounded_artifact_scale(). Tune primal_delta rather than treat
//        this kNumericalError as load-bearing.
//
//    The verdict-site face refinement runs between the two: once the
//    classification has said kInfeasible, the closed working face is refined
//    further -- against the same unregularized system the candidate solve
//    targets, but to a target stated in ROW units. Which twin runs IS DECIDED BY
//    PROVENANCE, NOT BY ws_algebra: EqpResult::refine_steps is >= 1 on every
//    bordered candidate and identically 0 on every eliminated one, so it is an
//    exact witness of the path that produced the candidate. The refined point is
//    adopted only if the face CLOSES, and it is then both what the classifier
//    re-reads and what a kInfeasible exit returns. An ADOPTING dead end re-enters
//    the ordinary would-be-kOptimal path and may continue the walk.
//
// 6. Trust-region soft bounds -- an l-infinity trust region around the current
//    SQP iterate, expressed the same way every other bound is.
//
//    EFFECTIVE BOUNDS, computed ONCE about the clamped seed primal x0, BEFORE
//    the seed's bound-state hints are materialized:
//        lo_eff(i) = max(lower(i), x0(i) - Delta),
//        up_eff(i) = min(upper(i), x0(i) + Delta),   Delta = opts.tr_radius.
//    Every subsequent bound read sees lo_eff/up_eff via a SHADOWED QpProblem
//    reference, so every function taking `const QpProblem &qp` is TR-aware.
//
//    Crossed effective bounds cannot happen: step 0 already rejected a crossed
//    real box.
//
//    THE kFixed FLIP. lo_eff(i) == up_eff(i) can only happen at Delta == 0 for a
//    variable not already genuinely kFixed. Every such variable is flipped to
//    kFixed before the loop runs, with tr_active set; an already-kFixed real
//    bound is left alone.
//
//    tr_active (size n, parallel to bound_state) IS A Separate activity set, not
//    a new BoundState: true at i iff the ratio test, the temporary-vertex repair
//    or the zero-radius flip pinned i at the TR side of its effective bound
//    rather than the real one (a coincidental tie is attributed to the real
//    bound). Applied once at the end of run(), on the FINAL working set only:
//      (a) a TR-pinned variable's bound_state reports kFree;
//      (b) its z entry is forced to 0 -- the loop still sees and acts on the
//          real priced multiplier, but that number is never exposed;
//      (c) none of this changes what the loop DID, only how the final ws/z are
//          reported.
//
//    Window-consistency rule. A seeded bound-state hint is applied against the
//    window, and a hint whose bound falls outside [lo_eff(i), up_eff(i)] is
//    DROPPED -- index i arrives kFree and the loop re-derives its activity.
//    Clamping such a hint to the window edge instead would break bound_state's
//    meaning; tr_active is the documented channel for a TR-tight edge. A hint
//    INSIDE the window is honoured unchanged.
//
//    Warm-start seed ingestion ignores tr_active BY CONSTRUCTION, so a variable
//    TR-pinned on the solve that produced `seed` already arrives kFree and the
//    TR pin is not carried into the new solve's working set.
//
//    Hot-start reuse interaction (border mode). K0's hashes never depend on
//    lower/upper, so a bound change can NEVER poison K0 reuse on fingerprint
//    grounds. What it CAN do is change ws.bound_state() at the seed, which reuse
//    condition (b) already treats as an ordinary working-set change.
//
//    Per-solve radius variation. tr_radius lives on QpOptions, which is
//    per-instance const, but every solve() overload also takes a
//    `const QpSolveOverrides &` resolved ONCE at the top of run(); every read site
//    consults those effective values. A shrink-radius retry loop therefore
//    shares one QpEngine across every retry radius and keeps hot-start reuse
//    wherever the ordinary conditions allow.
//
//    Unbounded-artifact guard and repair synergy. is_runaway() and
//    repair_temporary_vertex() both read bounds through the same shadowed `qp`,
//    so with a finite tr_radius is_runaway() can never fire for a TR-bounded
//    variable and the repair's "no finite bound to pin" failure cannot occur.
//
//    Bit-identical off path. At the +inf default no QpProblem copy and no
//    effective-bounds vector is materialized, and the shadowed `qp` aliases the
//    caller's problem directly. QpSolution::tr_active is still allocated
//    unconditionally on every solve, all false.
//
// 6b. The export invariant on z: a free variable carries no bound price.
//    For every index i, on EVERY status this engine can return:
//        bound_state[i] == kFree  =>  z(i) == 0.0
//    Enforced at the point of export in run(). `refine_on_face` satisfies the
//    same invariant by a DIFFERENT route; a third producer must re-derive it
//    rather than assume it is inherited.
//
//    ONE-WAY GUARANTEE: a PINNED index's z is the price the last price() call
//    computed, which on a kIterationLimit exit may be one working set stale. `kFixed`
//    is silently outside this invariant.
//
// --- Degeneracy ---
//
// With QpOptions::independent_working_set (default) the working set is kept
// linearly independent (detail/qp/walk/ws_independence.h): an entry detector runs on the
// first factorization and after untested growth or an over-count (Debug
// asserts that an over-count is always found), and each ratio-test blocker is
// tested against the pass's factor (a ride's too: 4c, THE DECLINED RIDE). A
// dependent blocker is EXCHANGED for a member (ExchangePick; Gill & Wong 2015,
// Result 3.4(b)); with no admissible
// member: a verified EXACT Farkas certificate (multipliers refined mu-free,
// residual within the rounding floor kCertExactKappa) ends kInfeasible
// (QpSolution::farkas), a verified TOLERANCED one (residual above the floor,
// not a proof for this QP) ends kNumericalError with the certificate kept, else the
// blocker is passed over when its predicted violation stays within
// feas_tol * row_scale, else the solve ends kNumericalError at the current
// iterate. Before any exchange, on an ordinary step, THE IMPLIED BLOCKER
// (QpEngine::blocker_implied_by_face): a blocker PROVED dependent
// (rho <= kDepTol, no shift-driven row involved) whose face value satisfies it
// (g + rho ||a|| ||x_face,free|| <= feas_tol * row_scale) cannot be crossed by
// the exact step, so its computed rate is the step's leak off the members; it
// is passed over while its predicted violation stays within the members'
// leak allowance (dep_implied_passovers), and otherwise falls back to the
// exchange it set aside, the unlock, then the end -- never a new end.
// The zero-motion re-entry rule (WalkSeen's point memory) makes a
// constraint released and re-entered at one point drop-exempt until the
// iterate moves; an exempt multiplier above opt_tol * stat_scale at the end
// is kNumericalError (zero_motion_exhausted). The integer screen can call an
// independent candidate dependent when the MANDATORY rows are dependent
// (counted: dep_screen_under_mandatory_dependence; the safe direction). A
// blocker the test leaves UNDECIDABLE (screen-negative, a stalled refinement)
// is decided exactly by a structural
// dependency when one exists (dep_structural_exact); else, on a border-stack
// pass, it takes the border retreat below; else it is admitted and the next
// pass's detector tests the grown set (dep_deferred_adds). AN UN-RUN TEST:
// a test that did not RUN is not one of those. With no factor for
// this pass's set nothing is computed -- rho is the NaN default and solves is
// 0 -- so the verdict is the integer screen's alone: positive it is an exact
// proof of dependence, negative the blocker is an ORDINARY ADD, the admission the
// walk makes without a dependency test, counted dep_unrun_tests. It is never a deferred add: that
// path charges the next pass to a re-check and marks the member
// known-dependent if the re-check removes it, on the strength of a rho that
// was never computed. A pass can reach the add site with no factor after
// repair_temporary_vertex FAILS -- see THE BOUNDED REPAIR below, which stops the walk
// running such a pass at all. A stalled test with
// rho >= kDepUndecidable is admitted as independent (dep_stall_admits). A deferred add that
// re-check removes is known-dependent at that point and is not re-admitted
// there on an undecided test (dep_known_dependent_refusals). THE BORDER
// RETREAT (once per solve, dep_border_retreats): when the rule would end the
// solve, or a blocker's test is undecidable, on a border-stack pass, the pass
// is redone on the bound-eliminated path. When K0
// is near-singular on the pinned directions its Schur complement carries O(1)
// rounding, the border step leaves its face, and the dependency coefficients
// are inaccurate (rho = 1.4e-3 and 0.34 measured where the exact value is 0):
// a limit of the border path's accuracy, not of the rule.
// THE DEPENDENCY RULES: (R-A) an exact structural dependency decides a
// candidate before any numerical "independent" at every growth site
// (dep_structural_first; ws_independence.h); (R-C') a kWrong
// inertia at the start repair or the terminal check is re-read mu-free: kOk overturns it,
// kSuspect only with a second eliminated read at dual_mu reading kOk (dep_inertia_rereads /
// dep_inertia_reread_flips; reread_wrong_inertia). (R-B): a zero-motion
// blocker with no admissible member, where the rule would otherwise end the solve,
// unlocks the members locked only by having entered at this point, min-ratio with
// lowest-index ties (dep_unlocks; ExchangePick, where the finiteness argument is).
// (R-E, the grey re-read): a candidate test that CONVERGED to "independent" with
// kDepTol < rho < kDepUndecidable is re-read at every growth site (test_candidate, after R-A)
// by running the refinement to its end on the same factor (certificate_coefficients: no
// factorization, at most kDepRefineSteps steps); rho' plus its rounding floor
// (kDepRereadKappa) <= kDepTol makes it DEPENDENT with the re-read coefficients, else the
// "independent" stands (dep_gray_rereads / dep_gray_reread_dependent). Stall, undecidable,
// screen and R-A verdicts are never touched. THEOREM (the safe direction): for every v,
// rho(v) = ||(a - A_W^T v)_free|| / ||a|| >= dist(a_free, span A_W,free) / ||a||, since A_W^T v
// is a point of that span; so a dependent verdict is CERTIFIED at the contract's own kDepTol
// and R-E can never call dependent a candidate farther than kDepTol from the span. Why the
// converged grey reading is not a distance: the test stops on the KKT residual, which sees the
// mu-solve's A_W u = mu v, while rho reads (H + delta) u -- amplified by ||H|| and by a
// rank-deficient A_W, which the residual does not see. The stall class is left alone: it is
// truly independent on the measured corpus, so no re-read is applied to it.
// THE BOUNDED REPAIR (two rules).
// (i) THE INTEGER SCREEN MAY NOT SKIP A REPAIR PIN. me + |W| + 1 > n proves the FAMILY
// {A_W, e_i} dependent; it proves e_i in span(A_W) -- which is what "a dependent pin leaves
// null(A_W), and so the inertia, unchanged" needs -- only when A_W is itself independent,
// which a rank-deficient equality Jacobian denies. At the add site the screen's
// reading is the SAFE direction; in the repair it is the unsafe one, because a skipped pin
// that would have cut the negative curvature costs the solve. So a screen-positive candidate
// is decided by the EXACT structural dependency alone and is otherwise TRIED
// (dep_repair_screen_pins), under a MEASURED BUDGET on its pins, which bounds its probe
// factorizations at twice that (repair_pin_budget below, with the distribution the bound
// comes from); a repair that stops on the budget fails, counted dep_repair_budget_stops. Measured
// on ACOPR118's majors 17-20: the screen fired after 70 pins and skipped the remaining 245, where
// pin 75 reads kOk and both algebras then certify at the objective the option-off walk reaches.
// (ii) A FAILED REPAIR DOES NOT LEAVE A PASS RUNNING ON WHAT IT LEFT BEHIND. The
// repair restores ws and x but not `face` and the border stack, which describe the last set
// it PROBED; the walk used to fall through into the same pass and run every dependency test
// at its add site with no factor that holds its working set -- which is how the un-run
// test above was reached. When the repair took away a factor view the pass HELD (dep_factor_view
// usable before the repair, unusable after), that pass is now SPENT (dep_repair_restarts),
// and the next one re-establishes the factor by the ordinary route: a fresh factorization on
// the eliminated path, sync_borders on the border path. Nothing is lost, because a failed
// repair moved neither ws nor x; a repair that never probed, or a pass that had no view to
// lose, runs on as before. GATED on
// independent_working_set: what a stale `face` costs is a dependency test with nothing to
// test against, and only this walk takes one, so the option-off walk stays byte-identical --
// which its role as the CONTROL arm against which the independent walk is measured requires.
// THE STANDSTILL RETREAT (standstill_retreats). On a border-stack pass of the
// independent walk whose inertia reads kWrong while the iterate carries a structural
// equality violation, a zero-motion pass -- or the second of two consecutive full steps (no
// blocker, alpha >= 1, no ride) -- takes THE BORDER RETREAT and arms the re-check. Such a
// walk cannot reach a KKT point of its face: the rows it stands off are the face's own, and
// kWrong on the border path is that factor's failure signature (exactly rank-deficient
// faces measured with a positive-definite reduced Hessian). A kOk standstill is left alone;
// any non-qualifying pass resets the full-step run. Once per solve, like every retreat.
// THE STAGNATION READING (independent_working_set; stagnation_drops, stagnation_stops). A run of
// ordinary full steps (no blocker, alpha >= 1, no ride, no row added by the shift refresh) keeps
// the working set fixed, so each step re-solves the same face's EQP from where the last one landed.
// When kStagnationSteps of them in a row neither lower the run's best objective by
// kStagnationObjectiveTol * max(1, |f|) nor halve its best working-row residual (a halving counts
// only while that best sits above the rows' floor, working_row_residual), the iteration
// stands at a fixed point the KKT-point test does not recognise -- a stationary point whose
// residual sits above opt_tol, or the regularization footprint of a face whose rows the step cannot
// meet: the zero-motion observation, made over a run instead of one pass. The next pass is then a
// KKT point of the working set FOR THE DROP RULE ALONE: no snap, and the drop it makes is the
// ordinary one (its ride and point-memory rules unchanged). It is never a KKT point for the
// classification. With nothing to drop, a residual the dual_mu footprint explains is first
// re-solved mu-free (refine_terminal_mu_free, as at the terminal classification) and the drop rule
// asked again on the refined multipliers; an adopted point with nothing to drop is, once per solve,
// the next pass's iterate, and with that resume spent ends the walk kIterationLimit at the adopted
// point (the pass never steps from it). A refusal is not remembered: a continuing reading re-runs
// the refine, one factorization, at each reading. Otherwise, still nothing to drop, the walk ends
// kIterationLimit at the iterate it stands on (an adopted one included) -- the minor cap's status,
// point and multipliers, reached early -- if that iterate meets its working rows, or if its
// residual is not below the run's best over the idle steps, or if that best, extrapolated, cannot
// bring the rows to their floor within the minors left (the cap's status either way); a run that
// can takes the pass's ordinary step. Each drop it makes spends one of kStagnationDropBudget; with
// the budget spent, the next reading ends the walk kIterationLimit at once. It certifies nothing.
// THE CYCLE-PROOF MEMORY (independent_working_set; cycle_events, cycle_stops, point_memory_holds;
// docs/notes/2026-12-qp-phase2-degeneracy.md, D1). The walk's moving steps are descent steps only
// in exact arithmetic on an independent working set; on a dependent one (non-unique multipliers, a
// released pin whose exact step is zero) a moving step may ascend, and a memory cleared by any
// motion lets the walk close a genuine cycle of working sets. Two rules make that impossible:
// THE LEVEL of an iterate is the pair (rho, f): rho its ROW LEVEL, the largest equality-row
// residual, working-row residual or violation of any other inequality row (a homotopy-shifted row)
// in units of that row's row_tolerance (on its rows when rho <= kInfeasibilityMarginFactor, THE
// EQUALITY DRIFT's structural margin), and f the objective, whose rounding floor is
// phi = kCycleObjectiveTol * max(1, |g'x| + |x'Hx| / 2). A level PROGRESSES over a reference when
// the rows improved (rho fell by more than kCycleObjectiveTol relative while off them) or did not
// get worse (on them, or no higher than the reference's) and f fell by more than phi
// (cycle_level_progress). On its rows this is the objective alone (the design's rule); off them
// the rows come first. No chain of progress returns to a level it left: each progress strictly
// lowers (max(rho, kInfeasibilityMarginFactor), f) lexicographically.
// (1) PROGRESS-KEYED POINT MEMORY. A moving step whose level progresses over the level the point
// memory was last cleared at clears it, as every moving step used to. Any other moving step keeps
// the memory's COUNT of releases and re-entries, so THE ZERO-MOTION CAP bounds them across such
// steps (point_memory_holds), and clears its per-point marks (exemptions, the exchange restriction,
// the known-dependent mark) as before. DEVIATION from the design's "exemptions persist", by
// measurement (docs/notes/2026-12-qp-phase2-degeneracy.md section 8): marks kept across
// non-descending steps end correct solves at the exhaustion test and the add-site dead end. The
// bounded restarts (the start repair, the post-probe restart, a gray return, the data-perturbation
// restore) clear the memory and the history below unconditionally.
// (2) THE WORKING-SET HISTORY (CycleHistory). At each pass whose working set differs from the
// previous pass's, the previous working set is recorded as LEFT (per working set the lowest such
// level, keyed by two independent 64-bit signatures of the bound states and working rows), and the
// current working set is looked up: a working set re-entered after the iterate has moved since it
// was last left at that level, at a level that does not progress over it, is a CYCLE EVENT. Both
// levels are L(x, S), read under the working set S they belong to with multiplier-free row
// tolerances (the feasibility floor), so a leave and a re-entry compare one function of the
// point; a data-perturbation activation
// starts a new data epoch (the history is cleared: levels on different data are not comparable).
// Re-entries with no motion in between are the point memory's (bounded by the cap) and are not
// events. The first cycle event of a solve arms the lazy data perturbation (degeneracy_band.h) and
// the least-index drop (the eligible member of smallest index, rows before bounds, replaces
// Dantzig's pick) and restarts the history, so the armed walk is ended only by a cycle of its own.
// kCycleEventBudget events with no progress of the best level between them end the walk
// kIterationLimit -- the minor cap's status, reached early -- at the best iterate (the lowest level
// any pass started from; its working set and that pass's multipliers), or at the current iterate
// when the best does not progress over it. It certifies nothing: its outcomes are the cap's status
// or the ordinary walk on perturbed ties. Termination: within one data epoch and between restarts a
// working set is re-entered after motion only at a level that progresses over the lowest it was
// left at (no progress chain closes, finitely many working sets), motion-free runs are bounded by
// the cap, cycle events are budgeted between progresses of the best level, of which a progress
// chain has finitely many, and a solve has at most 2 + mi + 2n epochs (an arming, one per member
// relaxed, a restore that disables activation).
// THE RELEASE RE-ADMISSION (independent_working_set; converged_refinement_arms). When
// the shift refresh re-admits the row the previous pass's drop released, every EQP solve of the
// rest of this solve takes THE CONVERGED REFINEMENT (eqp_solve.h) in place of its one mu-free
// step; once per solve, dual_mu and the factor state untouched. The release was on a residual
// dual_mu's footprint excused (the row sat mu*|lambda| off its bound while working, and its
// allowance collapses to the feasibility floor once released); a face whose smallest singular
// value is below what dual_mu resolves then cycles release -> re-admission until the minor cap.
// Converging puts the iterate on the row before it is released, at the same dual_mu. It replaces
// the dual_mu rung (x1e-2, at most twice) that answered the cycle before it, which took mu up to
// 1.5 decades below the backend's static-pivot floor (2394 perturbed pivots measured on one
// face); dual_regularization_decreases, which counted that rung, is identically 0. Nothing is
// certified; a walk that never re-admits a released row is untouched, bit for bit. Under
// EXACT FACE STEPS (below, experimental) every solve already converges, so this arming is inert.
//
// EXACT FACE STEPS (qp.converged_refinement, EXPERIMENTAL, default off;
// docs/notes/2026-12-walk-degenerate-faces.md). Every EQP solve takes THE CONVERGED REFINEMENT
// (eqp_solve.h) from the first pass: the step meets its own working rows to the refinement
// floor, not to the dual_mu footprint dual_mu * |lambda|. WHY: a constraint IMPLIED by the
// working set, c_r = A_W' v, has rate c_r'p = v' A_W p along a step, which is exactly 0 for a
// step in the face and dual_mu * v' lambda for the one-step answer. On the flat (LP-like) faces
// of degenerate vertices lambda carries the 1/primal_delta of the regularized ray, so that rate
// is O(1): implied constraints "block" at zero motion, the add site meets them as dependent
// blockers, and the pass-over / exchange / unlock / rank-repair chain ends the solve
// (dep_blocker_terminations); the same footprint, accumulated over moving steps, is the drift
// off rows already met (its first root cause). MEASURED (the QP oracle harness, the same
// note): it is the largest single lever on honest failures of solvable QPs. No factorization is
// added; nothing is certified by it; the walk's decisions are unchanged in kind.
// THE STRICT ROW CERTIFICATE (qp.strict_row_certificate, EXPERIMENTAL, default off;
// the same note). The row contract (worst_row_ratio) reads a working inequality row on BOTH sides
// when its multiplier carries stationarity (lambda_j max|a_j| > optimality_tol * the KKT-point
// test's scale): a priced row the point is not on is a complementarity error the one-sided reading
// could not see. And a contract still past 1x once the gray returns are spent is NOT certified:
// the exit is counted (optimal_row_gray_exits), the terminal certificate is still read, and the
// answer leaves kInexact with the reason row_gray (the certificate's own reason first if it
// failed on its own), so the caller's acceptance rule decides, as for every other gray reason.
// Neither adds a loop: the reading feeds the existing bounded gray return; the rest is an exit.
// What exact face steps remove, and what answers it instead Each of the
// three below is armed under converged_refinement only, so with the option off the walk is the
// walk without exact face steps:
// - THE DEAD-END ROW CERTIFICATE. The one-step answer on an INCONSISTENT working face is the
//   regularized compromise point, which the terminal classification read and certified
//   infeasible; the exact step leaves the box instead and its blocker is dependent, so the walk
//   meets the contradiction at the add site. A dead end that would end kNumericalError on an
//   iterate with a structural row violation reads verify_terminal_farkas there (a proof on the
//   QP's data, any iterate): kInfeasible, dead_end_farkas_certificates. Uncertified:
//   dead_end_uncertified_violations. An exit.
// (THE ONE-STEP FALLBACK, a second complete walk with converged_refinement off whose verdict was
//   adopted, was REMOVED (docs/notes/2026-12-qp-fallback-removal.md): it adopted only on QPs the
//   default walk already solves, ran outside the per-solve minor cap, and its ledger/dump/counter
//   accounting was the first walk's. Every public solve is one run().)
// - THE VERIFIED PROBE (4b). After a zero-multiplier probe drop the exact step is zero (the
//   dropped multiplier was zero), so no ride is armed and the face's kWrong ends at the saddle
//   exit; the one-step residual used to arm THE DECLINED RIDE, which undid the drop. Under exact
//   steps a probe's kWrong is kept only with a usable negative-curvature direction (the saddle
//   exit's search, oriented as the exit orients it); else the member is restored as on kOk
//   (probe_unverified_restores).
// - THE ASCENT SADDLE RIDE / THE ASCENT REFUSAL (4c). On a kWrong face whose step is a verified
//   ascent but leaves its rows (where the footprint branch declines), the face's verified
//   negative-curvature direction is ridden instead (ascent_saddle_rides); with none, the ascent
//   is not taken and the solve ends kNumericalError (ascent_refusals).
//   MEASURED: BRITGAS repeated an exact 7-pass ascent cycle to its minor cap.
//
// THE ROW-ACCURACY CAP (docs/notes/2026-12-row-accuracy.md). Armed, like the
// mechanisms above, under converged_refinement, and only when the caller
// passes a finite QpSolveOverrides::row_accuracy_cap. On a face whose row stiffness is far below
// dual_mu the regularized step ignores a row and the converged refinement cannot take the
// footprint back out (its contraction there is dual_mu / (dual_mu + stiffness) ~ 1): the answer
// is certified with the row residual inside the row contract yet LARGER than the outer
// iteration's own infeasibility, and the SQP then takes an ascent direction for h (ALLINITC
// major 20: 3.3e-12 against h_k = 8.2e-13). So at a would-be kOptimal exit the terminal polish
// (dual_mu = 0 on the face) also opens when row_accuracy_reading's l1 residual exceeds
// max(cap, its rounding floor); the entry counts as row-triggered (a candidate must close every
// row's contract and is not refused for stationarity at rounding) and is adopted only under the
// polish's own acceptance test, so the cap can make the answer more exact and never certifies
// anything the walk would not. Counted in row_accuracy_polish_opens. Adds no loop: one polish,
// which the exit already had.
//
// THE DEAD-END RANK REPAIR (ws_independence.h, rank_repair). Where the add-site rule
// would END the solve -- no admissible member and no verified certificate (kRejected) or no
// pass-over within tolerance -- on an ordinary step, after the border retreat, the WORKING
// SET ITSELF is read for numerical rank: its rows on the free columns, without the walk's
// regularized factor. The regularized dependency test cannot see a dependency whose singular
// value sits below what dual_mu and primal_delta resolve -- with H singular on most of the face
// the delta pivots are the backend's to perturb -- so a STALLED test admits an exactly dependent
// pin and a CONVERGED one carries coefficients polluted by residual / sigma_min into an exchange
// that keeps the wrong member (MEASURED: YORKNET's and BRITGAS's elastic rungs,
// sigma_min 1e-16 against a next singular value of 1e-5). The face such a set describes can be
// INCONSISTENT (no point meets every member): the walk then steps toward a point that does not
// exist, every blocker is "dependent" by the integer screen, and the rule ends the solve on a
// feasible QP. When the set is rank-deficient the members on its null directions are released
// until it is full rank: on an inconsistent direction the member whose constraint the face
// without it satisfies STRICTLY (Farkas' orientation), on a consistent one the member with the
// largest share of the direction, the face unchanged. A consistent dependence of the mandatory
// rows alone is left to the dual regularization; an inconsistent direction with no member of the
// right orientation releases nothing. The released members are marked released at this point
// (WalkSeen), their multipliers cleared, and the walk resumes from the same iterate. NOTHING IS
// CERTIFIED HERE: every later exit is the ordinary walk's, so the repair can change only a solve
// that would otherwise have ended dep_blocker_terminations or dep_certificate_rejections, and it
// can neither certify an infeasible QP nor certify a point the classifier would not. FINITE:
// kRankRepairBudget analyses per solve. Counted rank_repairs, rank_repair_releases (also in
// ws_drops), rank_repair_misses.
// THE REFUSED-BLOCKER EXCHANGE. The add site refuses a known-dependent blocker whose
// regularized test is undecided at zero motion: it has no coefficients, so no exchange. On a
// FULL-RANK set the rank repair then misses and the no-admissible-member rule ends the solve on a
// feasible QP: the detector scales its threshold with the largest member norm while the candidate
// test scales with the candidate's own, so the blocker is admitted, removed, then refused. Where
// that rule would end the solve, after the rank repair, on an ordinary pass on the eliminated
// factor, and the pass-over sequence's FIRST blocker was so refused, its coefficients are derived
// mu-free (certificate_coefficients) and, when decided (rho < kDepUndecidable), the ordinary
// exchange, then the R-B unlock, is offered for it at the step that reached it; the pass-overs
// counted since are put back. A later blocker's R-B unlock is offered before this exchange, by
// choice. None admissible: the solve ends as before. NOTHING IS CERTIFIED HERE: it can change only
// a solve that would otherwise end dep_blocker_terminations. Counted dep_refused_exchanges.
// THE TERMINAL MU-FREE REFINEMENT: a terminal point that would
// read kInfeasible by its structural violation is first re-solved mu-free on its face and
// adopted when it satisfies every row and bound (terminal_mu_refines /
// terminal_mu_refine_rescues; refine_terminal_mu_free). With
// the option off, the delta/mu regularization keeps a dependent KKT
// factorizable and the dependent rows split the multiplier; a degenerate
// stall is bounded by max_iter.

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

#include <fmt/format.h>

#include <hven/core/ledger.h>
#include <hven/core/pattern_hash.h>
#include <hven/detail/core/stop_poll.h>
#include <hven/detail/kkt/border_ops.h>
#include <hven/detail/kkt/kkt_assembly.h>
#include <hven/detail/kkt/kkt_factor.h>
#include <hven/detail/kkt/schur_complement.h>
#include <hven/detail/qp/qp_dump_writer.h>
#include <hven/detail/qp/qp_experimental.h>
#include <hven/detail/qp/qp_problem.h>
#include <hven/detail/qp/qp_solve_overrides.h>
#include <hven/detail/qp/walk/bordered_eqp.h>
#include <hven/detail/qp/walk/degeneracy_band.h>
#include <hven/detail/qp/walk/eqp_solve.h>
#include <hven/detail/qp/walk/terminal_certificate.h>
// The walk's READ-ONLY test seam (docs/testing.md; CLAUDE.md §8). It compiles
// to NOTHING without HVEN_TESTING, and it is included HERE rather than in
// src/qp/walk/walk_engine.cpp so that that TU gains no line and its one `assert`'s
// __LINE__ immediate cannot move -- see walk_trace.h's own note.
#include <hven/detail/qp/walk/walk_trace.h>
#include <hven/detail/qp/walk/ws_independence.h>
#include <hven/detail/qp/working_set.h>
#include <hven/linear/symmetric_factor.h>
#include <hven/qp/qp_types.h>

namespace hven::detail {

// THE SIZE-DERIVED QP ITERATION CAP. QpOptions::max_iterations (qp_types.h)
// defaults to the sentinel 0, meaning "derive the cap from this subproblem's
// size"; a positive value is an explicit absolute cap and wins outright.
//
//     base  =  n + mi + #bounded          (qp_cap_base)
//     cap   =  max(kQpMaxIterFloor, kQpMaxIterCoeff * base)
//
// #bounded COUNTS *REAL* BOUNDS, NOT EFFECTIVE ONES -- load-bearing: the SQP
// driver passes a FINITE trust-region radius on every subproblem, so counting
// the EFFECTIVE box would make #bounded == n unconditionally. qp_cap_base
// reads the CALLER'S OWN qp.lower/qp.upper, before section 6's window.
constexpr Index kQpMaxIterFloor = 500;
constexpr Index kQpMaxIterCoeff = 5;

// n + mi + #bounded, over the CALLER'S problem (real bounds, pre-trust-region
// -- see the note above).
inline Index qp_cap_base(const QpProblem &qp) {
    const Index n = qp.n();
    Index bounded = 0;
    for (Index i = 0; i < n; ++i) {
        if (qp.has_lower(i) || qp.has_upper(i)) {
            ++bounded;
        }
    }
    return n + qp.mi() + bounded;
}

inline Index derived_qp_max_iter(Index base) {
    return std::max(kQpMaxIterFloor, kQpMaxIterCoeff * base);
}

// The cap this solve actually runs at: an engaged QpOptions::max_iterations wins
// outright; an empty one derives from size.
inline Index effective_qp_max_iter(const QpProblem &qp, std::optional<Index> requested) {
    return requested ? *requested : derived_qp_max_iter(qp_cap_base(qp));
}
// Direction components below this are not considered to move a constraint.
constexpr double kEngineDenomTol = 1e-12;
// The box rule for a face re-solve, which moves x without a ratio test (the verdict-site face
// refinements, the mu-free terminal refinement, the certificate's face re-solve): its point is
// taken only if it carries no FREE variable further outside [lower, upper] than x does. A
// variable inside its bounds stays inside; one already outside does not move further out.
// Pinned coordinates are not examined: every face re-solve substitutes their bound exactly.
bool moves_free_variable_out(const QpProblem &qp, const WorkingSet &ws, const Vec &from,
                             const Vec &to);
// A ratio within this of 1 counts as blocking at the full step; see step 3.
constexpr double kEngineStepTieTol = 1e-9;
// Relative window inside which two drop candidates' violations are a tie.
constexpr double kEngineDropTieTol = 1e-12;
// Hard cap (relative to the row's scale) on how much constraint violation the
// regularization allowance in row_tolerance() may absorb. On an INCONSISTENT
// row the regularized solve satisfies Ai x - dual_mu*lambda = bi by
// construction, so the residual IS dual_mu*|lambda| exactly and lambda grows
// without bound as the contradiction sharpens; uncapped, the allowance would
// always cover the violation and kInfeasible would be unreachable.
constexpr double kInfeasibilityAbsorbTol = 1e-6;
// Runaway threshold for the unbounded-artifact guard, as a fraction of
// 1/primal_delta. When a QP is unbounded below in some direction, the only
// thing stopping the regularized solve is the primal_delta ridge:
// stationarity degenerates to delta*x = -g and the iterate runs off to
// ~|g|/primal_delta -- which is why the threshold is relative to
// 1/primal_delta rather than an absolute size. 0.1/primal_delta is 1e7 at the
// defaults, an order of magnitude beneath the observed ~2e8 artifact while
// still admitting genuinely large physical-scale solutions.
constexpr double kUnboundedArtifactFactor = 0.1;
inline double unbounded_artifact_scale(const QpOptions &opts) {
    return kUnboundedArtifactFactor / opts.primal_regularization;
}
// Multiple of a row's tolerance a violation must clear before it counts as
// evidence of infeasibility (see violation_is_structural).
constexpr double kInfeasibilityMarginFactor = 10.0;
// The Farkas certificate's rounding floor: its residual is EXACT
// iff <= kCertExactTol = kCertExactKappa * (n + m) * eps * ||y||_1 * max_k ||a_k||
// (QpFarkasCertificate::exact_tol). Standard model, fl(a op b) = (a op b)(1 + d),
// |d| <= eps: box_part = s c - Ae^T y_e - Ai^T y_i sums at most m + 1 products
// per entry, so its computed error is <= (m + 1) eps ||y||_1 max_k ||a_k||; y is
// the mu-free-refined solution of the (n + m)-dimensional KKT system, whose
// backward error is O((n + m) eps) relative to the same product. (n + m) covers
// both; kappa = 10 is the safety factor. ||y||_1 counts the blocker's own unit
// coefficient, max_k runs over c and the rows with y_k != 0, m = me + |W|.
constexpr double kCertExactKappa = 10.0;
// Hard floor, relative to the row's own scale, beneath the verdict-site face
// refinement's per-row target (see QpEngine::face_row_target). A residual
// flattens out at ~1e-16 of the row's scale and then oscillates in the last
// bit, so this stops the loop rather than spending Schur solves on rounding
// noise. It is a backstop, not the rule: at any sane feas_tol the classifier's
// own tolerance is orders above it and is what actually ends the loop.
constexpr double kVerdictRefineRelFloor = 1e-14;
// THE TERMINAL MU-FREE REFINEMENT (refine_terminal_mu_free): the
// iterative-refinement steps taken on the dual_mu = 0 bound-eliminated factor
// BEYOND solve_eqp's own mandatory one, each kept only while the unregularized
// KKT residual strictly falls. Two: the mu-free solve is already accurate to
// O(primal_delta) and the steps only polish that; a face they cannot close is
// left to the existing classification.
constexpr Index kTerminalMuRefineSteps = 2;

// THE TERMINAL POLISH's refinement budget
// (QpEngine::polish_terminal_point, and polish_eqp_unregularized which takes
// them). Steps against the FULLY unregularized residual -- dual mu and the
// primal delta both backed out -- on the polish's own mu-free factor, each kept
// only while that residual strictly falls. TWO, for the same reason
// kTerminalMuRefineSteps is two: the mu-free solve of the final face is already
// accurate to O(primal_delta * ||x* - x_k||) and each step contracts that by
// another factor of order primal_delta / lambda_min(Z'HZ), so two steps take a
// 1e-08-sized bias past 1e-16 wherever they converge at all, and a face they
// cannot close in two they will not close in ten (the guard stops them at the
// first).
constexpr Index kTerminalPolishSteps = 2;

// THE TERMINAL POLISH's ENTRY TEST (polish_footprint_open), as a multiple of
// feas_tol: the worst COMPLEMENTARITY PRODUCT at a would-be kOptimal point --
// |slack|/row_scale times |multiplier|, over the working rows and the pinned
// bounds (detail::terminal_kkt) -- that must be reached before the polish's
// stage-2 factorization is spent.
//
// THE PRODUCT IS THE RIGHT QUANTITY because it is what a CONSUMER reads. The
// regularized row identity leaves a working row slack by dual_mu*|lambda|, and a
// driver's own KKT check prices that slack by lambda again, so what it sees is
// dual_mu*lambda^2 -- the B-1 term. A footprint invisible in that product is
// invisible, full stop.
//
// A HUNDRED, i.e. 1e-07 at the QpOptions defaults, which is ONE DECADE beneath
// the 1e-06 kkt_tol both drivers default to (SqpOptions, IpmOptions): a product
// below it cannot move any consumer's complementarity check even after the
// driver's own scaling, and one above it can. MEASURED, on the 27-problem HS
// battery at kSchurBorder, and the calibration is why the factor is not 1:
//
//   factor    factorizations   stage-2 solves   stage-2 adoptions
//   1         432              145              58
//   100       288              1                1
//
// -- at a factor of 1 the gate fired at nearly every certified exit for a 40 %
// adoption rate and cost 145 factorizations against a baseline of 320 before the proximal centring,
// and EVERY fixture it fixed is green at 100 as well. (288 is BELOW that 320
// baseline, because the EQP-site polish removes the extra pass per face the
// proximal answer's O(primal_delta) bias used to cost.)
//
// A THIRD DISJUNCT WAS MEASURED AND REMOVED: the DUAL FOOTPRINT
// (mu_footprint_open: a working row whose dual_mu*|lambda| exceeds its own
// tolerance) is this product's square root and fires two decades wider for
// nothing a consumer sees -- at a factor of 1 with that disjunct in place the HS
// battery spent 145 stage-2 solves for 58 adoptions.
constexpr double kTerminalPolishComplFactor = 100.0;

// THE CERTIFICATE'S DATA HALF (section 5), as multiples of feas_tol on
// detail::terminal_kkt's two primal readings at a would-be kOptimal point.
//
// ROWS: kInfeasibilityMarginFactor, the classifier's own structural margin -- a
// violation past 10x a row's tolerance is what the walk already calls structural
// where no footprint excuses it, so the data half asks exactly that of the exported
// point with the footprint excuse taken away. The reading is the worst relative row
// (equality, inequality, bound), each against max(1, |b_j|, ||a_j||_1 ||x||inf), the
// scale every row test of this engine reads, so the gate is invariant to a row's
// scaling and to the size of x.
//
// PRODUCT: kTerminalPolishComplFactor, i.e. 1e-07 at the defaults, one decade under
// the drivers' kkt_tol: the worst |residual|/row_scale * |multiplier| over the
// equality rows, the working rows and the pinned bounds, each DIVIDED BY ITS OWN LOCAL
// DUAL SCALE (CertificateReading::product). The division makes the verdict
// invariant to the objective's scaling, as every other certificate reading is: scaling f
// by s scales every multiplier and every stationarity term by s. Unscaled, the product
// refused rounding-level points of elastic rungs whose penalty multipliers reach
// 1e8-1e11 (YORKNET's ladder: rows 5e-16, product 3e-7; HS15's elastic rung at rho 2e8:
// rows 9e-14, product 9e-6). The scale is LOCAL so that nothing which does not touch row
// j can inflate it: a global dual scale let one decoupled variable pinned under z = 1e9
// switch the product off for every other row (a review fixture).
// When row j's own multiplier dominates its local scale the reading is at most
// rel_j / ||a_j||inf, i.e. the row's slack relative to its scale -- the side the rows
// reading cannot see on a working inequality or a pinned bound held SLACK under a
// multiplier (a KKT point of the shifted row, not of the QP). When the multiplier is
// small against the stationarity terms on its own columns, a slack of up to
// 100 feas_tol * local_scale / |multiplier_j| (relative) passes: the objective error such
// a slack carries is |multiplier_j| * slack, at most 100 feas_tol * local_scale *
// row_scale. THE LIMITATION, stated: the bound is relative to the local stationarity
// terms, not absolute, so a row priced at a small fraction of the gradient magnitude on
// its columns can stand off its row by more than the footprint and still certify; the
// objective error that buys is bounded by the expression above. (A sizing measurement
// -- 165 of 11,339 benchmark kOptimal exits past the product bound -- read the
// UNSCALED product.)
//
// STATIONARITY: the free-block stationarity residual BEYOND ROUNDING
// (CertificateReading::stationarity_beyond_rounding), relative to free_block_stationarity's
// GLOBAL scale, within 10 opt_tol. The KKT-point test certification is reached through reads it
// normwise at 1x opt_tol on the same scale, but on the pass's point and before the polish and the
// gray returns; the data half re-reads it on the EXPORTED (x, lambda), so every term of the
// certificate is read last, from the QP's data, on what leaves the engine. A correct exit reads
// <= 1x; the decade above is rounding room for the re-read. Its scale is global, as the
// upstream test's is: a decoupled block with large gradient terms widens it for every column.
//
// OFF THE WORKING SET: every exported lambda_i on a non-working row and z
// on a free variable must be exactly zero (CertificateReading::off_working).
//
// SLACK: the product's limitation above is reached in practice (HS101 under the
// quasi-Newton SQP certified a working inequality held 471-578 feas_tol slack under lambda 100-1000
// against a local scale of 1.3e5), so a working inequality row or pinned bound whose multiplier is
// NOT ROUNDING-ZERO must also sit within kCertificateGateSlackFactor feas_tol of its bound,
// relative to its row scale (CertificateReading::slack). Rounding-zero means |multiplier_j|
// ||a_j||inf <= kCertificateGateRoundingZeroFactor * u * s_j, s_j the row-local scale and u = eps /
// 2 (CRESC4's lambda ~ 1e-21 against s ~ 161). It compares a max with a max, so on a non-uniform
// row a column reached through a tiny coefficient can exempt a multiplier the row's other columns
// resolve; what it bounds is |multiplier_j| slack_j <= 100 u s_j slack_j / ||a_j||inf. Both sides
// are in row or local-scale units, so the test is invariant to the objective's scaling. Equality
// rows need no slack test: the rows reading holds them two-sided at 10 feas_tol.
//
// UNREAD: z on a pinned column is read only for its sign, as a term of t_i and in that bound's
// product and slack, never against the column's residual. The data is assumed finite: an Inf in g
// on a pinned column makes the global stationarity scale infinite and that reading vacuous.
constexpr double kCertificateGateRowFactor = kInfeasibilityMarginFactor;
constexpr double kCertificateGateComplFactor = kTerminalPolishComplFactor;
constexpr double kCertificateGateStationarityFactor = 10.0;
constexpr double kCertificateGateSlackFactor = 100.0;
constexpr double kCertificateGateRoundingZeroFactor = 100.0;

// THE CERTIFICATE'S DATA HALF's verdict on a certificate_reading (defined below terminal_kkt): a
// READING, NOT ENFORCED (read by the stationarity-witness reading). Every
// comparison is `<=` or `==`, so a NaN reading refuses; the reading's reductions are
// NaN-sticky, so a NaN term anywhere reaches the verdict.
struct CertificateReading;
inline bool certificate_data_half_holds(const CertificateReading &r, double feas_tol,
                                        double opt_tol);

// THE ENTRY TEST's SECOND DISJUNCT (polish_footprint_open): the multiple of
// opt_tol a terminal point's free-block STATIONARITY residual, relative to its own
// scale, must reach before stage 2 is spent.
//
// THIS IS THE POLISH'S TARGET, and it is the one quantity the EQP-site polish
// cannot reach on its own. The KKT-point test of section 5 stops as soon as that
// residual is within opt_tol * scale, which is correct and is where it should
// stop; the walk it replaced kept stepping until ||p|| fell under step_tol and on
// a bound-constrained fixture family that was four decades further (`kkt_stationarity`:
// 9.19e-14 under the earlier stopping rule against 9.20e-10 at the tolerance). One
// mu-free re-solve of the final face reaches 1e-16 there, so the polish buys back
// the accuracy for ONE factorization instead of the extra passes.
//
// 1e-3, i.e. THREE DECADES of the point's own tolerance left to gain. Below it
// there is nothing worth a solve: a face already at 1e-6 of its tolerance is at
// rounding or is flat, and a flat face's residual is one no re-solve removes (the
// polish's strict-decrease guard rejects it at both sites). The COST of this
// disjunct lands in `terminal_polish_solves` and NOT in `factorizations` -- see
// that counter's note, which is also why this disjunct is affordable at all.
constexpr double kTerminalPolishStatFactor = 1e-3;

// THE TERMINAL POLISH'S ACCEPTANCE SLACK, on each of the
// three KKT residuals: a candidate may leave one of them up to this factor WORSE,
// and must leave one of them better BY this factor, before it is adopted.
//
// WHY IT IS NOT 1 (an exact `<=`, which is what an earlier version shipped). On
// `ACOPR57_def`/qp0 the mu-free candidate improves the worst row residual from
// 6.14e-07 to 1.20e-14 -- SEVEN DECADES -- and lands its stationarity at 1.80e-14
// against the incumbent's 1.64e-14, which is one ulp of that quantity in the wrong
// direction. Under an exact test that single ulp decides the adoption, and WHICH
// SIDE of it the two numbers fall on is not a property of the algorithm: MEASURED,
// the production library adopts and the HVEN_TESTING recompile of the same TU
// (tests/CMakeLists.txt's walk-seam target) does not, and the exported objective
// then differs by 3.2e-05 relative between two builds of one source. A factor
// makes the decision depend on the decades and not on the ulp.
//
// 4, and it is a ROUNDING factor rather than a tuning knob: it is two bits, far
// below the decade a polish that is worth its factorization moves, and far above
// the last-digit noise two builds of the same expression can differ by. The
// "strictly better" half is strengthened with it in the same motion -- a candidate
// must now improve a residual by a FACTOR OF 4, where before any improvement
// however small was enough -- so the slack does not widen adoption: it moves the
// decision from a tie-break to a margin on both sides.
//
// AND IT APPLIES TO THE TWO DUAL RESIDUALS ONLY. The worst ROW/BOUND violation is
// compared exactly, because feasibility is the one thing the polish may never
// trade: MEASURED, with the factor on the row half as well a candidate up to 4x
// LESS feasible than the incumbent is adoptable, and on an elastic relaxation whose
// incumbent rows sit at 1e-3 that is enough for the exported point to read a
// STRUCTURAL violation -- a census of feasible problems went to 16 open relaxations
// certified infeasible against its own claim of 0.
constexpr double kTerminalPolishWorseFactor = 4.0;

// THE STEP'S ROW-DRIFT FLOOR, relative to a row's own
// scale: below it a drift off a closed working row is not refused.
//
// WHY THERE IS A FLOOR AT ALL. The refusal routes into the suspect-stall ladder,
// which is GLOBAL by design -- it raises `primal_delta` for the whole remaining
// solve and discards the border state -- so a refusal is not a cheap observation
// and a check that fires on ordinary accuracy changes every route downstream of
// it. MEASURED without a floor: three driver fixtures lose their premises to a
// solve that ran at 1e-05 primal_delta after three rungs, one of them
// (`WarmStart.FullStepModeInheritsElasticAndRestoration`) reading
// `suspect_escalations` 3 against its pinned 0 and never reaching the restoration
// row it exists to test.
//
// 1e-3 OF THE ROW'S SCALE. The pathology is a drift of ORDER ONE relative to the
// scale -- `dual_mu * |lambda|` with `|lambda| ~ 1/primal_delta`, which is 1e-08 /
// 1e-08 = O(1) at the defaults, and 0.5 on the fixture that found it
// (`indefinite_equality_qp`, reduced Hessian exactly 0 on the face). Three decades
// beneath that and two above `face_row_target`, so the check still sees anything
// the regularization's own term can produce and says nothing about a solve that is
// merely a few decades short of exact.
constexpr double kEqpRowDriftFloor = 1e-3;

// --- Inertia gate (see the header contract's section 4b) ---

// What one factorization's reported inertia says about the system that was
// factorized. Three verdicts, not two: "wrong" and "unknowable" demand
// different responses.
enum class InertiaVerdict {
    kOk,      // trustworthy AND equal to the expectation
    kSuspect, // untrustworthy: perturbed pivots, or counts that do not sum to n
    kWrong,   // trustworthy AND different from the expectation
};

// Gate one factorization's InertiaEvidence against an expected (positive,
// negative) eigenvalue count. `expected_pos + expected_neg` must be the
// factorized matrix's dimension -- an expectation of zero zero-eigenvalues is
// part of what is being asserted. Call sites pass `detail::kkt_inertia(kkt)`.
//
// Rule order: non-kObserved evidence -> kSuspect; present-and-nonzero
// perturbed pivots -> kSuspect (a perturbed factorization reports an inertia
// that looks exactly like a genuine one, and pardiso raises no error for that
// matrix; absent evidence, as on Accelerate, does not trigger the rule); a
// short sum -> kSuspect (a zero eigenvalue means the factorization did not see
// the matrix this expectation describes); exact match -> kOk, else kWrong.
inline InertiaVerdict inertia_verdict(const hven::linear::InertiaEvidence &e, Index expected_pos,
                                      Index expected_neg) {
    if (e.state != hven::linear::InertiaEvidence::State::kObserved) {
        return InertiaVerdict::kSuspect;
    }
    if (e.perturbed_pivots.has_value() && *e.perturbed_pivots != 0) {
        return InertiaVerdict::kSuspect;
    }
    const Index pos = static_cast<Index>(e.positive);
    const Index neg = static_cast<Index>(e.negative);
    if (pos + neg != expected_pos + expected_neg) {
        return InertiaVerdict::kSuspect;
    }
    return (pos == expected_pos && neg == expected_neg) ? InertiaVerdict::kOk
                                                        : InertiaVerdict::kWrong;
}

// THE CONVEX CERTIFICATE's structural test (section 4c). True iff every
// STORED entry of H is exactly 0.0 off the diagonal and >= 0 on it: an exact proof,
// with no tolerance and no factorization, that H is positive semidefinite on all of
// R^n -- an LP is the case H == 0. A NaN entry fails. O(nnz(H)).
// A +inf DIAGONAL entry PASSES (!(+inf >= 0.0) is false). Unreachable from an engine entry: the SQP
// driver refuses a non-finite subproblem before any QP engine runs (subproblem_data_finite,
// src/sqp/driver/sqp_evaluation.cpp, tested by
// TraceMessagesSqp.ANonFiniteSubproblemIsOneNonFiniteFailureLine and
// ResumeNonfiniteHessian.ShippedDefaultsFailHonestly), and every engine entry refuses one handed to
// it directly (QpProblem::validate_values). The second-order report's basis
// (detail::qp_convexity_basis) requires finiteness itself as well.
inline bool hessian_is_nonneg_diagonal(const SpMatRM &H) {
    for (Index r = 0; r < H.outerSize(); ++r) {
        for (SpMatRM::InnerIterator it(H, r); it; ++it) {
            if (it.row() == it.col() ? !(it.value() >= 0.0) : it.value() != 0.0) {
                return false;
            }
        }
    }
    return true;
}

// --- Suspect-stall escalation ladder (section 4b's SUSPECT-STALL GATE) ---
//
// What a would-be-kOptimal exit off a kSuspect factorization does when the
// free-block stationarity check fails: multiply primal_delta by
// kSuspectDeltaFactor and resume, at most kMaxSuspectEscalations times, then
// report kNumericalError. ONE DECADE PER RUNG, matching the driver's elastic
// penalty ladder (kElasticRhoFactor in detail/sqp/globalization/elastic.h); no exact
// Hessian/primal_delta cancellation survives a 10x change in delta. THREE
// RUNGS, i.e. delta 1e-8 -> 1e-5 at the defaults. Per-SOLVE.
constexpr double kSuspectDeltaFactor = 10.0;
constexpr Index kMaxSuspectEscalations = 3;

// THE REGULARIZATION FOOTPRINT's rung (section 4c): the effective dual_regularization is
// multiplied by kDualRegDecreaseFactor, never to 0. A mu below the backend's static-pivot floor
// reads kSuspect on perturbed pivots and escalates nothing: the suspect ladder answers only a
// refused EQP answer or a kSuspect would-be-kOptimal exit failing free-block stationarity
// (section 4b); the exit's gates guard it. (The release re-admission took the same rung, at most
// twice, until it was replaced by the converged refinement.)
constexpr double kDualRegDecreaseFactor = 1e-2;

// --- The temporary-vertex repair's BUDGET ------------------------------------
//
// `repair_temporary_vertex` pins free variables one at a time, probing the inertia after
// each, until the gate reads kOk or the candidates run out. Before this budget the INTEGER
// SCREEN (me + |W| + 1 > n) skipped every candidate once it fired, which bounded the loop
// by accident and at the wrong place: the screen proves the FAMILY {A_W, e_i} dependent,
// not e_i in span(A_W), and those differ exactly when A_W is rank-deficient -- which a
// rank-deficient equality Jacobian makes routine. Removing that accident needs a REAL
// bound, and this is it:
//   pin budget = max(kRepairPinFloor, ceil(n / kRepairPinDivisor))
// It bounds the PROBE FACTORIZATIONS as well, by construction: the pin loop probes once per
// pin and the release pass at most once per pin, so a repair probes at most twice its pin
// budget, and never more than 2n.
//
// MEASURED, two populations. (a) 838 repairs replayed from dumps -- a 51-dump corpus of
// dependency failures on both algebras, the whole HS sweep, and ACOPR118's majors 17-20 on both
// algebras: 832 succeed, and the pins a SUCCESSFUL repair tries are p50 1, p90 1, p95 2, p99 134,
// max 161; the largest fraction of n any of them used is 75/344 = 0.218, then 161/824 = 0.195. (b)
// The repairs IN-CELL on the SQP benchmark's `default` ACOPR118 and ACOPP118 cells, with the
// repair unbounded (scratch instrumentation): 20 repairs, all succeed, the largest 118 pins at
// n = 344 = 0.343 -- each cell's first, cold subproblem -- the next 99. Pins scale with n, so
// the bound is a fraction of n: 1/2 clears the largest measured fraction by 1.46x (an
// earlier 1/3, derived from (a) alone, cut that 118-pin repair in both cells and moved both
// trajectories). Below n = 16 the floor governs; there the largest measured is 4 pins at
// n = 5, which the floor of 8 clears by 2x (n = 2's one pin by 8x). NOTHING MEASURED IS CUT:
// the budget exists to bound the pathology the screen used to bound by accident (an unbounded
// repair can spend n probe factorizations, and n more releasing, on one attempt). A repair
// that stops on it is counted QpCounters::diagnostics.dep_repair_budget_stops and FAILS, with every
// consequence a failed start repair has -- on a truly indefinite face the walk has no way
// off it and ends kNumericalError, which is what the screen produced whenever it aborted a
// repair. THE COST WHEN IT BINDS is therefore real, and pinned
// (QpE2Fix8Budget in tests/qp/seam/test_qp_unrun_dependency_test.cpp): a fraction of n cannot see
// the INERTIA DEFICIT, so a QP needing more pins than the budget -- H = -I on n = 12 needs
// all twelve, its budget is 8 -- is cut where the unbounded repair would have succeeded. None of
// the measured repairs is; a deficit-aware budget is future work. THE BUDGET IS
// independent_working_set ONLY: the option-off walk has neither screen nor dependency test, so it
// never had the accidental bound this replaces, and bounding it now would restrict the declared
// CONTROL arm. That its repair is unbounded is a known limitation.
constexpr Index kRepairPinFloor = 8;
constexpr Index kRepairPinDivisor = 2;
inline Index repair_pin_budget(Index n) {
    const Index fraction = (n + kRepairPinDivisor - 1) / kRepairPinDivisor; // ceil(n / 2)
    return fraction > kRepairPinFloor ? fraction : kRepairPinFloor;
}

// THE DEAD-END RANK REPAIR's analyses per solve (Degeneracy; ws_independence.h, rank_repair). The
// finiteness of the walk across repairs rests on this cap alone: a repair moves neither x nor the
// minor cap, and the walk between repairs keeps its own arguments. MEASURED on a rank-deficient
// battery: at most 2 repairs per solve (SAWPATH elastic qp1), 1 elsewhere.
constexpr Index kRankRepairBudget = 8;

// THE GRAY RETURNS: the walk's returns to the loop from the certifying site. A certified point
// whose worst row is still past 1x of row_tolerance after the polish (adopted, refused or reverted)
// goes back for one ordinary step instead of certifying, at most this many times per solve, and
// only while the previous return's step added a working-set member (the first return is always
// taken); past the budget it certifies and the exit is counted (optimal_row_gray_exits). MEASURED:
// a YORKNET qp5 certified point moved 6.88 floor units off one row is closed after 8 returns (each
// a degenerate add the ordinary step takes); 2 left it certified gray.
constexpr Index kGrayReturnBudget = 16;

// THE TERMINAL CERTIFICATE'S REPAIRS (stage B; terminal_certificate.h,
// docs/notes/2026-12-qp-terminal-certificate.md section 9). Per solve: the unregularized face
// re-solves a failed certificate may spend (each one factorization, charged to
// resolves and not to `factorizations`, as the terminal polish's is), and the
// returns to the walk a sign or complementarity failure may take (each a release of the member
// the failing condition names). A gray-row failure returns under kGrayReturnBudget, shared with
// the row contract's own returns. A second-order failure gets one fresh inertia read of the
// terminal face per solve and nothing else.
constexpr Index kCertificateResolveBudget = 2;
constexpr Index kCertificateReturnBudget = 2;

// THE STAGNATION READING (section 4): the length of the idle full-step run that is read as a KKT
// point of the working set, the objective decrease, relative to max(1, |f|), that counts as
// progress within it, and the readings a solve may answer with a drop.
constexpr Index kStagnationSteps = 10;
constexpr double kStagnationObjectiveTol = 1e-12;
constexpr Index kStagnationDropBudget = 4;

// THE CYCLE-PROOF MEMORY (section 4): the objective's rounding floor relative to
// max(1, |g'x| + |x'Hx| / 2) (a recurring working set's objective repeats to ~1e-13 relative on
// ACOPP118's cycles; the stagnation reading's own resolution), and the cycle events a solve
// may take with no progress of the best level between them: the first arms the perturbation and
// the least-index drop, the second ends the walk.
constexpr double kCycleObjectiveTol = 1e-12;
constexpr Index kCycleEventBudget = 2;

/// @brief THE PROGRESS ORDER of the cycle-proof memory (section 4): true iff the level (rho, f)
///        progresses over (rho_ref, f_ref) -- rho fell by more than kCycleObjectiveTol relative
///        while the reference is off its rows (rho_ref > kInfeasibilityMarginFactor), or rho is no
///        higher than max(kInfeasibilityMarginFactor, rho_ref) and f fell by more than @p phi.
///        Each progress strictly lowers (max(rho, kInfeasibilityMarginFactor), f)
///        lexicographically, so no chain of progresses returns to a level it left.
bool cycle_level_progress(double rho, double f, double phi, double rho_ref, double f_ref);

/// @brief THE WORKING-SET HISTORY of the cycle-proof memory (section 4, rule 2): per working set,
///        the lowest level it was LEFT at, and the cycle-event test at each re-entry.
///
/// THE LEVEL L(x, S) = (row_level(x, S), f(x)) is a function of the point and the working set
/// alone. A working set's leave level and its re-entry level are both read under THAT working set:
/// its working rows count their absolute residual, every other inequality row its violation, and
/// each row's tolerance is the smallest row_tolerance can grant it (feasibility_tol x row scale,
/// no regularization footprint), so no pass's multipliers enter it. (At the footprint's cap,
/// points ~1e-7 off the rows read as on them, where only f is compared, and genuine row progress
/// there read as a cycle: NET3 default major 42.) A working set S is left at
/// the lower of L(x, S) at the pass that first runs on another set (S was left there after an
/// add) and the lowest L(., S) a pass started from while S was current (S was left there by a
/// drop: the step then ran on the smaller set, off S's dropped row).
///
/// THE DATA EPOCH: the levels read the QP's rows and bounds in place, and a data-perturbation
/// activation moves them; levels recorded on different data are not comparable, so new_epoch()
/// clears the history and the current set's run (the current set is kept, and is recorded under the
/// new data when it is left). Epochs are finite: an activation relaxes at least one member not yet
/// relaxed (at most mi + 2n per arming), and a restore disables activation for the rest of the
/// solve (its own restart() clears everything).
class CycleHistory {
  public:
    /// @param qp            the walk's effective QP, read at every call (a data-perturbation
    ///                      activation moves its rows and bounds in place).
    /// @param ae_row_norm1  ||Ae_j||_1 per equality row; @param ai_row_norm1 the same for Ai.
    /// @param opts          the walk's effective options (feasibility_tol, dual_regularization).
    CycleHistory(const QpProblem &qp, const Vec &ae_row_norm1, const Vec &ai_row_norm1,
                 const QpOptions &opts);

    /// @brief The history's row level of @p x under the working rows @p working (sorted or not).
    double row_level(const Vec &x, const std::vector<Index> &working) const;

    /// @brief One pass, at the iterate @p x it starts from, on the working set with signatures
    ///        (@p sig1, @p sig2) and working rows @p working; @p f the objective there with
    ///        rounding floor @p phi, @p moves the walk's moving-step count so far. Records the
    ///        previous working set as left when the set changed.
    /// @return true iff this pass is a CYCLE EVENT: the working set was left before, the iterate
    ///         has moved since, and L(x, S) does not progress over the level it was left at.
    bool on_pass(std::uint64_t sig1, std::uint64_t sig2, const std::vector<Index> &working,
                 const Vec &x, double f, double phi, Index moves);

    /// @brief A new data epoch (a data-perturbation activation): history and run cleared, current
    /// set kept.
    void new_epoch();
    /// @brief A bounded restart: history, current set and run cleared.
    void restart();
    /// @brief The history alone cleared (the solve's first cycle event).
    void clear_history();
    /// @brief Working sets recorded as left.
    std::size_t size() const { return history_.size(); }

  private:
    struct Leave {
        std::uint64_t sig2 = 0;
        double rho = 0.0;
        double f = 0.0;
        Index stamp = 0;
    };
    const QpProblem &qp_;
    const Vec &ae_row_norm1_;
    const Vec &ai_row_norm1_;
    double tol_factor_ = 0.0;
    mutable std::vector<std::uint8_t> working_mark_;
    std::unordered_map<std::uint64_t, Leave> history_;
    bool have_last_ = false;
    std::uint64_t last_sig1_ = 0;
    std::uint64_t last_sig2_ = 0;
    std::vector<Index> last_working_;
    bool run_valid_ = false;
    double run_rho_ = 0.0;
    double run_f_ = 0.0;
};

// THE LATCH AND ITS REASON (section 4): a conditioning latch's CULPRITS are the pins whose
// entry in C's near-null or dominant direction is at least kLatchCulpritFrac of that
// direction's largest; it releases at the latest on the kLatchChangedEntries-th
// border_candidate entry on a working set other than the one it latched on -- a bound, not a
// measurement: it caps the re-tests skipped between two releases.
// A conditioning latch is MILD when its C is not nearly singular and its condition estimate is
// within kLatchMildCondFactor of schur_cond_max; a mild latch releases on ANY change of its pin
// set. Calibrated on BRITGAS and ACOPR57 (fe0172e5).
constexpr double kLatchCulpritFrac = 1e-3;
constexpr Index kLatchChangedEntries = 16;
constexpr double kLatchMildCondFactor = 100.0;

// Section 4b's SUSPECT-STALL GATE, invariant half (ii). The QP MODEL's
// stationarity residual r = H x + g + Ae^T lambda_e + Ai^T lambda_i,
// restricted to the FREE variables (a pinned variable's r(i) IS the bound
// multiplier z(i), already judged by the drop rule's sign test, while a free
// variable's z(i) is zero by construction, so r(i) there is the whole
// first-order condition). Returns the inf-norm over the free block and
// reports, through `scale`, the largest term that went into r.
//
// THE THRESHOLD IS SCALED, unlike this file's other (absolute) opt_tol tests:
// this one reads a GRADIENT RESIDUAL, which scales with the objective, so an
// absolute test would refuse every suspect exit on a large-objective problem.
// scale >= 1 always, so it errs toward false REFUSALS (a bounded, recoverable
// kNumericalError) rather than a false certificate.
//
// NaN IS A FAILURE, NOT A PASS: the accumulation below is NaN-STICKY, and the
// VERDICT is taken by free_block_is_stationary. Deliberately NOT a
// general-purpose KKT checker: primal feasibility and multiplier signs are
// judged by the classification branch that calls it.
inline double free_block_stationarity(const QpProblem &qp, const Vec &x, const WorkingSet &ws,
                                      const Vec &lambda_e, const Vec &lambda_i, double &scale) {
    const Vec hx = qp.H.selfadjointView<Eigen::Upper>() * x;
    Vec r = hx + qp.g;
    scale = std::max({1.0, hx.lpNorm<Eigen::Infinity>(), qp.g.lpNorm<Eigen::Infinity>()});
    if (qp.me() > 0) {
        const Vec ae_term = qp.Ae.transpose() * lambda_e;
        r += ae_term;
        scale = std::max(scale, ae_term.lpNorm<Eigen::Infinity>());
    }
    if (qp.mi() > 0) {
        const Vec ai_term = qp.Ai.transpose() * lambda_i;
        r += ai_term;
        scale = std::max(scale, ai_term.lpNorm<Eigen::Infinity>());
    }
    double worst = 0.0;
    for (Index i = 0; i < qp.n(); ++i) {
        if (ws.bound_state()[static_cast<std::size_t>(i)] != BoundState::kFree) {
            continue;
        }
        const double ri = std::abs(r(i));
        // NaN IS STICKY, and it takes an explicit test to make it so.
        // BOTH one-liners are wrong here, in opposite directions:
        //   std::max(worst, ri)  DROPS a NaN ri and returns `worst`;
        //   !(ri <= worst)       lets a NaN worst be OVERWRITTEN by the next
        //                        finite component.
        // Returning immediately is the only form under which a single NaN
        // anywhere in the free block decides the verdict.
        if (std::isnan(ri)) {
            return ri;
        }
        if (ri > worst) {
            worst = ri;
        }
    }
    return worst;
}

// The suspect-stall gate's DECISION, factored out of run() so the comparison
// and its test cannot drift apart. `residual`/`scale` are
// free_block_stationarity's two outputs.
//
// WRITTEN AS `<=`, NOT `!(>)`: every comparison against NaN is false, so
// `residual <= tol` is FALSE for a NaN residual and the caller's `!stationary`
// routes it to the escalation ladder. `residual > tol` would instead certify
// kOptimal on a NaN.
inline bool free_block_is_stationary(double residual, double scale, const QpOptions &opts) {
    return residual <= opts.optimality_tol * scale;
}

// THE DUAL SIGN READ: the largest WRONG-SIGNED multiplier of
// the working set -- -z(i) at a lower pin, +z(i) at an upper pin, -lambda_i(r)
// on a working row whose shift is 0 (`shift` null: every working row; the certificate passes null)
// -- or 0. kFixed pins and equality rows are not sign-constrained. NaN-STICKY, like
// free_block_stationarity: a NaN multiplier returns NaN.
inline double worst_wrong_sign(const QpProblem &qp, const WorkingSet &ws, const Vec &lambda_i,
                               const Vec &z, const Vec *shift) {
    double worst = 0.0;
    const auto take = [&worst](double v) {
        if (std::isnan(v) || std::isnan(worst)) {
            worst = std::numeric_limits<double>::quiet_NaN();
        } else if (v > worst) {
            worst = v;
        }
    };
    for (Index row : ws.active_ineq()) {
        if (shift == nullptr || !((*shift)(row) > 0.0)) {
            take(-lambda_i(row));
        }
    }
    for (Index i = 0; i < qp.n(); ++i) {
        const BoundState st = ws.bound_state()[static_cast<std::size_t>(i)];
        if (st == BoundState::kAtLower) {
            take(-z(i));
        } else if (st == BoundState::kAtUpper) {
            take(z(i));
        }
    }
    return worst;
}

// The certificate's SIGN HALF decision: dual feasible within the KKT-point
// test's own relative tolerance. Written as `<=` so a NaN refuses.
inline bool dual_signs_hold(double wrong_sign, double scale, const QpOptions &opts) {
    return wrong_sign <= opts.optimality_tol * scale;
}

// THE TERMINAL POLISH's three KKT residuals, all
// three RELATIVE to their own scales so that "worse" is a comparison between
// two points of the same face and not between two units:
//
//  - `stationarity`: free_block_stationarity divided by the scale that function
//    reports, i.e. the quantity the KKT-point test and the suspect-stall gate
//    both read, in units of opt_tol.
//  - `rows`: the worst row (equality, inequality) or bound violation divided by
//    that row's own scale -- worst_structural_violation's row_scale and
//    refine_terminal_mu_free's box rule, in units of feas_tol.
//  - `complementarity`: the worst |slack| * |multiplier| product over the WORKING
//    rows and the PINNED bounds, the slack relative to the row's scale. It is
//    the quantity the regularization's footprint shows up in and the one the B-1
//    family reads at the NLP level: a regularized row identity leaves a working
//    row slack by dual_mu*|lambda|, so this product is dual_mu*lambda^2 there
//    and the driver's own complementarity check sees it.
struct TerminalKkt {
    double stationarity = 0.0;
    double rows = 0.0;
    double complementarity = 0.0;

    bool all_finite() const {
        return std::isfinite(stationarity) && std::isfinite(rows) && std::isfinite(complementarity);
    }
};

inline TerminalKkt terminal_kkt(const QpProblem &qp, const WorkingSet &ws, const Vec &x,
                                const Vec &lambda_e, const Vec &lambda_i, const Vec &z) {
    TerminalKkt out;
    double stat_scale = 1.0;
    const double stat = free_block_stationarity(qp, x, ws, lambda_e, lambda_i, stat_scale);
    out.stationarity = stat / std::max(stat_scale, 1e-300);

    const double xmag = x.lpNorm<Eigen::Infinity>();
    if (qp.me() > 0) {
        const Vec resid = qp.Ae * x - qp.be;
        for (Index j = 0; j < qp.me(); ++j) {
            const double row_scale =
                std::max({1.0, std::abs(qp.be(j)), qp.Ae.row(j).cwiseAbs().sum() * xmag});
            const double rel = std::abs(resid(j)) / row_scale;
            out.rows = nan_sticky_max(out.rows, rel);
            out.complementarity = nan_sticky_max(out.complementarity, rel * std::abs(lambda_e(j)));
        }
    }
    if (qp.mi() > 0) {
        const Vec resid = qp.Ai * x - qp.bi;
        for (Index j = 0; j < qp.mi(); ++j) {
            const double row_scale =
                std::max({1.0, std::abs(qp.bi(j)), qp.Ai.row(j).cwiseAbs().sum() * xmag});
            out.rows = nan_sticky_max(out.rows, nan_sticky_max(0.0, resid(j)) / row_scale);
            // In the working set? The list is index-ordered, and this is the same
            // binary search QpEngine::in_working runs on the same vector (a private
            // static this free function cannot name).
            const auto &aw = ws.active_ineq();
            if (std::binary_search(aw.begin(), aw.end(), j)) {
                out.complementarity = nan_sticky_max(
                    out.complementarity, std::abs(resid(j)) / row_scale * std::abs(lambda_i(j)));
            }
        }
    }
    for (Index i = 0; i < qp.n(); ++i) {
        const double below = qp.lower(i) - x(i);
        const double above = x(i) - qp.upper(i);
        const double bound = below >= above ? qp.lower(i) : qp.upper(i);
        const double row_scale = std::max({1.0, std::abs(bound), xmag});
        // Inside its bounds it adds nothing (without bounds the quotient would be -inf / inf).
        if (const double outside = nan_sticky_max(below, above); !(outside <= 0.0)) {
            out.rows = nan_sticky_max(out.rows, outside / row_scale);
        }
        const BoundState st = ws.bound_state()[static_cast<std::size_t>(i)];
        if (st != BoundState::kFree) {
            const double at = st == BoundState::kAtUpper ? qp.upper(i) : qp.lower(i);
            out.complementarity = nan_sticky_max(out.complementarity,
                                                 std::abs(x(i) - at) / row_scale * std::abs(z(i)));
        }
    }
    return out;
}

// THE ROW-ACCURACY CAP's reading (the note at QpSolveOverrides::row_accuracy_cap
// and THE ROW-ACCURACY CAP under Degeneracy above). `residual` is the l1 linearized violation of
// the MANDATORY rows at x -- sum |a_j x - b_j| over the first `eq_rows` equality rows plus
// sum max(0, a_j x - b_j) over the working inequality rows -- in the QP's own units, read
// WITHOUT row scales and without the dual_mu*|lambda| footprint allowance: it is the quantity the
// SQP's infeasibility measure h (sum |c_E| + sum max(0, c_I)) becomes at the linearization, on
// the rows a re-solve of the face can repair. `floor` is its ROUNDING LEVEL: the first-order
// forward-error bound of evaluating each residual in floating point, gamma_k (|a_j|^T |x| +
// |b_j|) with gamma_k = k u, k = nnz(a_j) + 1 (the dot product and the subtraction), summed over
// the same rows -- below it a residual is indistinguishable from zero in the walk's arithmetic,
// so a cap below it is read as the floor. A NaN anywhere makes `residual` NaN.
struct RowAccuracyReading {
    double residual = 0.0;
    double floor = 0.0;
    /// Past the cap: !(residual <= max(cap, floor)), so a NaN residual reads exceeded.
    bool exceeds(double cap) const { return !(residual <= std::max(cap, floor)); }
};

inline RowAccuracyReading row_accuracy_reading(const QpProblem &qp, const WorkingSet &ws,
                                               const Vec &x, Index eq_rows) {
    constexpr double kUnit = 0.5 * std::numeric_limits<double>::epsilon();
    RowAccuracyReading out;
    const auto read = [&](const SpMatRM &A, const Vec &b, Index j, bool one_sided) {
        double dot = 0.0;
        double mag = 0.0;
        double nnz = 0.0;
        for (SpMatRM::InnerIterator it(A, j); it; ++it) {
            dot += it.value() * x(it.col());
            mag += std::abs(it.value()) * std::abs(x(it.col()));
            nnz += 1.0;
        }
        const double r = dot - b(j);
        out.residual += one_sided ? ((r > 0.0 || std::isnan(r)) ? r : 0.0) : std::abs(r);
        out.floor += (nnz + 1.0) * kUnit * (mag + std::abs(b(j)));
    };
    const Index me = std::min(eq_rows, qp.me());
    for (Index j = 0; j < me; ++j) {
        read(qp.Ae, qp.be, j, false);
    }
    for (const Index j : ws.active_ineq()) {
        read(qp.Ai, qp.bi, j, true);
    }
    return out;
}

// THE CERTIFICATE'S DATA HALF's reading of an exported (x, lambda_e, lambda_i, z), from
// the QP's own data and nothing else. A READING, NOT ENFORCED; the stationarity-witness reading
// reads it. EVERY reduction here is NaN-STICKY (detail::nan_sticky_max): one NaN term anywhere, in
// the exported vectors or in the QP's data, makes the reading it enters NaN, and
// certificate_data_half_holds refuses a NaN.
//
//  - `rows`: terminal_kkt's rows reading -- the worst relative row (equality two-sided,
//    inequality one-sided, bound), each against max(1, |b_j|, ||a_j||_1 ||x||inf).
//  - `product`: THE ROW-LOCAL COMPLEMENTARITY PRODUCT. For each equality row,
//    working inequality row and pinned bound j: |residual_j| / row_scale_j * |multiplier_j|,
//    divided by j's LOCAL dual scale -- the largest stationarity-term magnitude on the columns j
//    touches, t_i = max(|g_i|, |(Hx)_i|, |(Ae'lambda_e + Ai'lambda_i)_i|, |z_i|) over i in
//    supp(a_j), joined by |multiplier_j| * ||a_j||inf (a pinned bound's support is its own
//    column, and its join is |z_i|). Scaling the objective by s scales every term and the scale
//    by s, so the verdict is invariant to it; and the scale is read only on j's own columns, so
//    no block that does not touch row j can inflate it (a GLOBAL dual scale could: a decoupled
//    variable pinned under z = 1e9 switched the product off for every other row).
//  - `stationarity_beyond_rounding`: the free-block stationarity residual BEYOND ROUNDING over
//    free_block_stationarity's scale: component i of Hx + g + Ae'lambda_e + Ai'lambda_i is a sum
//    of c_i terms whose magnitudes add to m_i, so evaluating it in double can leave
//    gamma_{c_i} m_i ~ c_i u m_i at an exact KKT point (Higham, Accuracy and Stability of
//    Numerical Algorithms, 2nd ed., section 3.1, unit roundoff u = eps / 2); this reads
//    max_i max(0, |r_i| - c_i u m_i) / scale (the measure of tests/qp/support/qp_dump.h's
//    qp_dump_kkt). A normwise residual can sit below what double resolves where large terms
//    cancel (SAWPATH's rung: terms of 2.4e13 summing to 3.6e2).
//  - `stationarity`: the normwise residual over the same scale (reported, not gated).
//  - `off_working`: the largest |multiplier| OFF the working set -- lambda_i on a non-working
//    row, z on a free variable. The pricing writes exact zeros there (QpEngine::price), and
//    neither of the readings above reads those entries, so a nonzero one is a multiplier the
//    certificate would export unread: the verdict requires exactly zero.
//  - `slack`: the worst |residual_j| / row_scale_j over the WORKING inequality rows
//    and the pinned bounds whose multiplier is not rounding-zero, i.e. |multiplier_j| ||a_j||inf >
//    kCertificateGateRoundingZeroFactor * u * s_j with s_j the same row-local scale the product
//    divides by (a pinned bound: ||a||inf = 1, s = t_i). A multiplier that is NaN counts as priced.
//  - `finite`: x, lambda_e, lambda_i and z are all finite.
struct CertificateReading {
    double rows = 0.0;
    double product = 0.0;
    double stationarity_beyond_rounding = 0.0;
    double stationarity = 0.0;
    double off_working = 0.0;
    double slack = 0.0;
    bool finite = true;
};

inline CertificateReading certificate_reading(const QpProblem &qp, const WorkingSet &ws,
                                              const Vec &x, const Vec &lambda_e,
                                              const Vec &lambda_i, const Vec &z) {
    CertificateReading out;
    const Index n = qp.n();
    // Every running maximum below is NaN-sticky (detail::nan_sticky_max keeps a NaN in either
    // argument).
    const auto smax = [](double acc, double v) { return detail::nan_sticky_max(acc, v); };
    // A multiplier is PRICED unless |mult| ||a||inf <= 100 u s (a NaN one is priced).
    const auto priced = [](double mult, double norm_inf, double local_scale) {
        constexpr double kRoundingZero =
            kCertificateGateRoundingZeroFactor * 0.5 * std::numeric_limits<double>::epsilon();
        return !(std::abs(mult) * norm_inf <= kRoundingZero * local_scale);
    };
    out.finite = x.allFinite() && lambda_e.allFinite() && lambda_i.allFinite() && z.allFinite();
    const auto &bs = ws.bound_state();
    const auto &aw = ws.active_ineq();
    const auto working = [&](Index j) { return std::binary_search(aw.begin(), aw.end(), j); };

    // The stationarity terms, per column.
    const Vec hx = qp.H.selfadjointView<Eigen::Upper>() * x;
    Vec atl = Vec::Zero(n);
    if (qp.me() > 0) {
        atl += qp.Ae.transpose() * lambda_e;
    }
    if (qp.mi() > 0) {
        atl += qp.Ai.transpose() * lambda_i;
    }
    Vec t(n);
    for (Index i = 0; i < n; ++i) {
        t(i) =
            smax(smax(smax(std::abs(qp.g(i)), std::abs(hx(i))), std::abs(atl(i))), std::abs(z(i)));
    }

    // Stationarity, normwise and beyond rounding, over free_block_stationarity's scale.
    double stat_scale = 1.0;
    out.stationarity = free_block_stationarity(qp, x, ws, lambda_e, lambda_i, stat_scale) /
                       std::max(stat_scale, 1e-300);
    {
        const Vec ones = Vec::Ones(n);
        const SpMatRM h_abs = qp.H.cwiseAbs();
        const SpMatRM h_pat = h_abs.cwiseSign();
        const Vec r = hx + qp.g + atl;
        Vec m = h_abs.selfadjointView<Eigen::Upper>() * x.cwiseAbs() + qp.g.cwiseAbs();
        Vec c = h_pat.selfadjointView<Eigen::Upper>() * ones + Vec::Constant(n, 1.0);
        if (qp.me() > 0) {
            const SpMatRM a_abs = qp.Ae.cwiseAbs();
            m += a_abs.transpose() * lambda_e.cwiseAbs();
            c += SpMatRM(a_abs.cwiseSign()).transpose() * Vec::Ones(qp.me());
        }
        if (qp.mi() > 0) {
            const SpMatRM a_abs = qp.Ai.cwiseAbs();
            m += a_abs.transpose() * lambda_i.cwiseAbs();
            c += SpMatRM(a_abs.cwiseSign()).transpose() * Vec::Ones(qp.mi());
        }
        constexpr double kUnitRoundoff = 0.5 * std::numeric_limits<double>::epsilon();
        double beyond = 0.0;
        for (Index i = 0; i < n; ++i) {
            if (bs[static_cast<std::size_t>(i)] != BoundState::kFree) {
                continue;
            }
            beyond = smax(beyond, std::abs(r(i)) - c(i) * kUnitRoundoff * m(i));
        }
        out.stationarity_beyond_rounding = beyond / std::max(stat_scale, 1e-300);
    }

    // One row's (or bound's) local product. A zero numerator reads zero whatever the scale (a
    // row with no multiplier or no residual); a NaN one stays NaN.
    const auto local_product = [](double rel, double mult, double local_scale) {
        const double num = rel * std::abs(mult);
        if (num == 0.0) {
            return 0.0;
        }
        return num / std::max(local_scale, std::numeric_limits<double>::min());
    };
    const auto row_reading = [&](const Eigen::SparseMatrix<double, Eigen::RowMajor> &A,
                                 const Vec &b, const Vec &resid, Index j, double mult,
                                 bool two_sided, bool read_product, bool read_slack, double xmag) {
        double norm1 = 0.0;
        double norm_inf = 0.0;
        double local = 0.0;
        for (Eigen::SparseMatrix<double, Eigen::RowMajor>::InnerIterator it(A, j); it; ++it) {
            norm1 += std::abs(it.value());
            norm_inf = smax(norm_inf, std::abs(it.value()));
            local = smax(local, t(it.col()));
        }
        const double row_scale = std::max({1.0, std::abs(b(j)), norm1 * xmag});
        const double viol = two_sided ? std::abs(resid(j)) : std::max(0.0, resid(j));
        // std::max above drops a NaN residual; the sticky max below keeps it.
        out.rows = smax(out.rows, std::isnan(resid(j)) ? resid(j) : viol / row_scale);
        if (read_product) {
            local = smax(local, std::abs(mult) * norm_inf);
            out.product =
                smax(out.product, local_product(std::abs(resid(j)) / row_scale, mult, local));
            if (read_slack && priced(mult, norm_inf, local)) {
                out.slack = smax(out.slack, std::abs(resid(j)) / row_scale);
            }
        }
    };
    const double xmag = x.lpNorm<Eigen::Infinity>();
    if (qp.me() > 0) {
        const Vec resid = qp.Ae * x - qp.be;
        for (Index j = 0; j < qp.me(); ++j) {
            row_reading(qp.Ae, qp.be, resid, j, lambda_e(j), true, true, false, xmag);
        }
    }
    if (qp.mi() > 0) {
        const Vec resid = qp.Ai * x - qp.bi;
        for (Index j = 0; j < qp.mi(); ++j) {
            const bool w = working(j);
            row_reading(qp.Ai, qp.bi, resid, j, lambda_i(j), false, w, w, xmag);
            if (!w) {
                out.off_working = smax(out.off_working, std::abs(lambda_i(j)));
            }
        }
    }
    for (Index i = 0; i < n; ++i) {
        const double below = qp.lower(i) - x(i);
        const double above = x(i) - qp.upper(i);
        const double bound = below >= above ? qp.lower(i) : qp.upper(i);
        const double row_scale = std::max({1.0, std::abs(bound), xmag});
        const double viol = std::max({0.0, below, above});
        out.rows = smax(out.rows, std::isnan(below) || std::isnan(above)
                                      ? std::numeric_limits<double>::quiet_NaN()
                                      : viol / row_scale);
        const BoundState st = bs[static_cast<std::size_t>(i)];
        if (st != BoundState::kFree) {
            const double at = st == BoundState::kAtUpper ? qp.upper(i) : qp.lower(i);
            out.product =
                smax(out.product, local_product(std::abs(x(i) - at) / row_scale, z(i), t(i)));
            if (priced(z(i), 1.0, t(i))) {
                out.slack = smax(out.slack, std::abs(x(i) - at) / row_scale);
            }
        } else {
            out.off_working = smax(out.off_working, std::abs(z(i)));
        }
    }
    return out;
}

inline bool certificate_data_half_holds(const CertificateReading &r, double feas_tol,
                                        double opt_tol) {
    return r.finite && r.rows <= kCertificateGateRowFactor * feas_tol &&
           r.product <= kCertificateGateComplFactor * feas_tol &&
           r.stationarity_beyond_rounding <= kCertificateGateStationarityFactor * opt_tol &&
           r.slack <= kCertificateGateSlackFactor * feas_tol && r.off_working == 0.0;
}

// --- Negative-curvature ride (see the header contract's section 4c) ---

// Relative threshold below which a direction's curvature counts as NOT
// positive. Applied to the RAYLEIGH QUOTIENT p'Hp / p'p, which lives on H's
// own eigenvalue scale -- so the threshold must be relative to that scale
// too, or it would classify H and 1000*H differently.
constexpr double kCurvatureTolFactor = 1e-12;

// THE ASCENT GUARD's REGULARIZATION FOOTPRINT (section 4c): the kWrong ride's row budget, as a
// fraction of each working row's multiplier-free floor feasibility_tol * row_scale. Strictly
// inside the shift test (1x the floor plus the footprint allowance) and the structural margin
// (kInfeasibilityMarginFactor times that), so a landing point inside it neither shifts a working
// inequality nor reads as drift, whatever the next face's multipliers.
constexpr double kFootprintRowBudget = 0.5;

// THE REGULARIZATION FOOTPRINT's dual_mu rungs per solve (section 4c). At 1 a reverted rung ends
// footprint rungs for the solve; a larger cap needs its own stop after a revert.
constexpr Index kMaxFootprintRungs = 1;

// THE REGULARIZATION FOOTPRINT's merit slope: along d at x, the slope of M = f + |A_W x - b_W|^2 /
// (2 mu) (every equality row and every working inequality row), and its rounding resolution
// kEngineDenomTol * (|gx| |d| + sum_W |r_j a_j'd| / mu).
struct FootprintSlope {
    double slope = 0.0;
    double tol = 0.0;
};
struct FootprintSlopeArgs {
    const Vec &x;
    const Vec &Aix; ///< Ai x
    const Vec &gx;  ///< H x + g
    const Vec &d;
    double mu;
};
inline FootprintSlope footprint_merit_slope(const QpProblem &qp, const WorkingSet &ws,
                                            const FootprintSlopeArgs &a) {
    double rows = 0.0;
    double rows_abs = 0.0;
    for (Index j = 0; j < qp.me(); ++j) {
        const double t = (qp.Ae.row(j).dot(a.x) - qp.be(j)) * qp.Ae.row(j).dot(a.d);
        rows += t;
        rows_abs += std::abs(t);
    }
    for (const Index j : ws.active_ineq()) {
        const double t = (a.Aix(j) - qp.bi(j)) * qp.Ai.row(j).dot(a.d);
        rows += t;
        rows_abs += std::abs(t);
    }
    FootprintSlope m;
    m.slope = a.gx.dot(a.d) + rows / a.mu;
    m.tol = kEngineDenomTol * (a.gx.norm() * a.d.norm() + rows_abs / a.mu);
    return m;
}

// THE REGULARIZATION FOOTPRINT's row budget at a landing point x: every equality row's |r_j| and
// every working inequality row's r_j (its infeasible side; slack is feasible) at most
// kFootprintRowBudget * feasibility_tol * row_scale, row_scale = max(1, |b_j|, |a_j|_1 |x|_inf)
// at x itself. A NaN fails.
struct FootprintBudgetArgs {
    const Vec &x;            ///< the landing point
    const Vec &ai_row_norm1; ///< |a_j|_1 per inequality row
    const Vec &ae_row_norm1; ///< |a_j|_1 per equality row
    double feasibility_tol;
};
inline bool footprint_rows_within_budget(const QpProblem &qp, const WorkingSet &ws,
                                         const FootprintBudgetArgs &a) {
    const double xmag = a.x.lpNorm<Eigen::Infinity>();
    const auto within = [&](double r, double b, double norm1) {
        const double row_scale = std::max({1.0, std::abs(b), norm1 * xmag});
        return r <= kFootprintRowBudget * a.feasibility_tol * row_scale;
    };
    for (Index j = 0; j < qp.me(); ++j) {
        if (!within(std::abs(qp.Ae.row(j).dot(a.x) - qp.be(j)), qp.be(j), a.ae_row_norm1(j))) {
            return false;
        }
    }
    for (const Index j : ws.active_ineq()) {
        if (!within(qp.Ai.row(j).dot(a.x) - qp.bi(j), qp.bi(j), a.ai_row_norm1(j))) {
            return false;
        }
    }
    return true;
}

// THE SADDLE EXIT's SHIFTED SEARCH (section 4c): the primal shift, relative to
// hessian_scale and added to the primal_delta in force, of the face re-factorized when the face's
// own factor yields no verified direction. A face with a cluster of zero-curvature directions
// factors at primal_delta with perturbed pivots, and the inverse operator's Lanczos then sees only
// them; shifted, that cluster maps to 1/sigma and a curvature below -sigma stays negative. A
// direction is still verified on H itself.
constexpr double kSaddleShiftFactor = 1e-6;

// Relative tolerance on "the ride direction lies in the null space of the
// working constraints" (ride_stays_in_working_set), stated relative to
// ||a_j|| * ||p||.
//
// 1e-8 rather than something near machine epsilon: the EQP is solved through a
// dual_mu-regularized KKT system, so even a consistent working row carries an
// irreducible dual_mu*|lambda| residual, while the cases this must REJECT miss
// by orders of magnitude more. This does NOT bound the residual at the LANDING
// point -- the test is direction-relative and the ride travels alpha along p,
// so the drift admitted is amplified by ~alpha; row_tolerance, not this
// constant, governs a residual-driven kInfeasible after a ride.
constexpr double kRideNullspaceTol = 1e-8;

// The H-scale kCurvatureTolFactor multiplies: the largest magnitude of any
// stored entry of H, floored at 1. max|H_ij| brackets ||H||_2 within a factor
// of n, costs one pass over the stored nonzeros instead of an eigensolve, and
// is exactly homogeneous in H, so scaling the objective leaves every ride
// decision unchanged.
//
// FLOORED AT 1 so a pure-LP H (entirely zero) still yields a usable (plain
// absolute, 1e-12) tolerance rather than 0: there the curvature is exactly 0,
// the ride branch is taken, and that is CORRECT.
inline double hessian_scale(const QpProblem &qp) {
    double s = 0.0;
    for (Index i = 0; i < qp.n(); ++i) {
        for (SpMatRM::InnerIterator it(qp.H, i); it; ++it) {
            s = std::max(s, std::abs(it.value()));
        }
    }
    return std::max(s, 1.0);
}

// --- Hot-start reuse fingerprints (see the header contract's HOT-START
// REUSE note) ---
//
// Both hashes are computed directly from the QpProblem's raw H/Ae/Ai
// matrices, never from an assembled K0, so the reuse check runs without
// paying for assembly. Neither ever touches g, be, or bi.

// FNV-1a mixing step (same FNV-1a family hven::pattern_hash uses). Feeds
// only `values_hash` below: the STRUCTURAL fingerprint is hven's combined
// pattern key and no longer mixes raw bytes.
inline void fnv1a_mix(std::uint64_t &h, const void *data, std::size_t len) {
    constexpr std::uint64_t kFnvPrime = 1099511628211ULL;
    const auto *bytes = static_cast<const unsigned char *>(data);
    for (std::size_t i = 0; i < len; ++i) {
        h ^= bytes[i];
        h *= kFnvPrime;
    }
}

// Mixes rows/cols/nnz as a separator BEFORE the value bytes: two matrices of
// different SHAPE can produce byte-identical value streams (mi=2 rows
// [1,0],[-1,0] vs mi=1 row [1,-1]). structural_hash is the primary guard
// against that class and is always checked alongside this one.
//
// A caller-supplied QpProblem matrix is not guaranteed to be COMPRESSED, so
// this hasher pays for a compressed copy only when the input needs one.
inline void mix_values(std::uint64_t &h, const SpMatRM &m_in) {
    SpMatRM tmp;
    const SpMatRM *mp = &m_in;
    if (!m_in.isCompressed()) {
        tmp = m_in;
        tmp.makeCompressed();
        mp = &tmp;
    }
    const SpMatRM &m = *mp;
    const Index rows = m.rows();
    const Index cols = m.cols();
    const Index nnz = m.nonZeros();
    fnv1a_mix(h, &rows, sizeof(rows));
    fnv1a_mix(h, &cols, sizeof(cols));
    fnv1a_mix(h, &nnz, sizeof(nnz));
    fnv1a_mix(h, m.valuePtr(), sizeof(double) * static_cast<std::size_t>(nnz));
}

constexpr std::uint64_t kFnvOffsetBasis = 14695981039346656037ULL;

// Condition (a): does K0's SPARSITY (never mind its values) still match what
// it was built from? K0's structure is fully determined by n, me, mi, and
// H/Ae/Ai's own nonzero patterns, so hashing the three raw patterns is
// equivalent to hashing an assembled K0's pattern -- without assembling one.
//
// The digest is hven's combined pattern key (feed_pattern,
// docs/pattern-hash.md), not a raw-byte FNV over the index arrays: it does
// not depend on host byte order or on SpMatRM::StorageIndex's width. No
// consumer compares it against anything but another call of this same
// function in the same process; 0 stays meaningful only as
// SqpWarmState::structure_hash's "no claim made" sentinel.
inline std::uint64_t structural_hash(const QpProblem &qp) {
    return combined_pattern_hash(qp.H, qp.Ae, qp.Ai);
}

// Condition (c): have H/Ae/Ai's VALUES changed?
inline std::uint64_t values_hash(const QpProblem &qp) {
    std::uint64_t h = kFnvOffsetBasis;
    mix_values(h, qp.H);
    mix_values(h, qp.Ae);
    mix_values(h, qp.Ai);
    return h;
}

// Border mode's entire persistent state (unused under kRefactorize): the one
// full-variable K0 the loop keeps factorized, the working rows built INTO it,
// and the live border stack that carries it from that working set to the
// current one. An empty `schur` means "K0 has not been built yet".
//
// An ENGINE-INSTANCE member (border_ below), not a per-solve local -- that is
// what lets a warm re-solve on the same QpEngine reuse K0's factorization
// outright. See the header contract's HOT-START REUSE and INVALIDATION POLICY.
//
// K0 gets its OWN KktFactor, separate from the elimination path's, so a
// fallback to solve_eqp does not destroy K0's factorization and silently
// invalidate the border stack's cached K0^-1 v columns.
//
// Copy and move are DELETED: `schur` holds a reference to the `kkt` member, so
// a moved BorderState would leave the SchurComplement pointing at the corpse.
// QpEngine therefore holds this through a std::shared_ptr -- see HotState's
// OWNERSHIP note.
//
// `latched` marks the pins-only dead end (border_candidate): bordering is
// abandoned for the current working-set SHAPE, the elimination path serves
// every iteration, and the border stack is deliberately NOT kept in sync.
// `latch_reason` says why (detail::take_latch); a conditioning latch on a rebuilt stack keeps the
// members it latched on (`latch_pins`, `latch_rows`), its culprits
// (`latch_culprits`; all three sorted), whether the C it latched on was only mildly
// past its limit (`latch_mild`), whether that C was read off a rebuilt stack
// (`latch_rebuilt`) and the entries it has held on a different working set
// (`latch_changed_entries`). All are read only while `latched`, and overwritten
// whenever a latch is taken.
enum class LatchReason : std::uint8_t { kCap, kConditioning };

struct BorderState {
    /// @param threads The owning engine's thread count, handed to K0's factor
    ///                at construction. 0 leaves the backend's own
    ///                default alone.
    ///
    /// @param dense   The owning engine's dense-arm policy. Neither
    ///                parameter has a default, so a construction site
    ///                that forgets the engine's policy does not compile.
    explicit BorderState(int threads, hven::linear::DensePolicy dense) : kkt(threads, dense) {}

    BorderState(const BorderState &) = delete;
    BorderState &operator=(const BorderState &) = delete;
    BorderState(BorderState &&) = delete;
    BorderState &operator=(BorderState &&) = delete;

    KktAssembly k0;
    std::vector<Index> k0_rows;
    std::vector<BorderLedgerEntry> ledger; // in SchurComplement::add_border order
    detail::KktFactor kkt;                 // configured by sqp_kkt_options(threads, dense)
    std::optional<SchurComplement> schur;
    bool latched = false;
    LatchReason latch_reason = LatchReason::kCap;
    std::vector<Index> latch_pins;
    std::vector<Index> latch_rows;
    std::vector<Index> latch_culprits;
    bool latch_mild = false;
    bool latch_rebuilt = false;
    Index latch_changed_entries = 0;

    // Stale-handle detection lives in the backend factor's own identity:
    // `analyze()` moves `kkt.factor.session_id()` and every successful
    // `factorize()` advances `kkt.factor.epoch()`, so rebuild_k0() stamps
    // nothing. See QpEngine::run()'s reuse condition (e).
};

// THE LATCH AND ITS REASON (section 4). Free functions of the border state alone, so the rule
// is readable -- and testable -- without a walk around it.
//
// Is the pins-only dead end still the situation we are in? While `pinned > schur_cap` it is,
// whatever the reason the latch was taken: pins can never be folded into K0
// (assemble_kkt_full eliminates nothing), so immediately after ANY rebuild_k0 the live stack is
// exactly the pins, every possible K0 is born past needs_refactorization() and bordering is
// unavailable at any price.
//
// Under the cap, the REASON decides. A kCap latch releases: testing the pin COUNT rather than
// "fewer pins than at latch time" keeps it from oscillating, the single release that crosses the
// cap costing exactly one rebuild, and a working ROW change never releases it -- the resumed
// state would still have dim() > schur_cap. A kConditioning latch taken on a stack that was only
// updated (`latch_rebuilt` false) releases at once, so the next entry verifies it on a rebuilt
// stack; one taken on a rebuilt stack releases when the working rows differ from those it
// latched on (they are K0's: another K0 borders another C), when one of its
// culprits has left `ws` (an eigenvector supported on pins that all stay is an eigenvector of
// the reduced C; at kLatchCulpritFrac this is a heuristic, a miss bounded by the mild rule and
// kLatchChangedEntries, and an arrival can cure even an indefinite C by interlacing), at any
// change of its pin set when it is mild (latch_mild), or on the kLatchChangedEntries-th entry on a
// set other than the one it latched on; otherwise it holds and counts border_latch_holds. Holding
// is correct because nothing reads K0 or the border stack while latched, and a release rebuilds K0
// from the CURRENT working set. The caller counts the release (border_latch_releases), where it
// rebuilds.
bool latch_still_holds(const WorkingSet &ws, BorderState &border, QpCounters &counters,
                       Index schur_cap);

// Take the latch for `ws` (border_solve_or_fall_back, where a rebuild would be a no-op): record
// its reason -- kCap when `pinned > schur_cap`, else kConditioning (C's condition estimate,
// near-singularity or exact singularity) -- whether `border`'s stack was `rebuilt` on this
// entry (rebuild_k0 and a full sync) rather than updated, and, for a conditioning latch on a
// rebuilt stack (an updated one is released at the next entry before any of this is read), the
// members it latched on; whether its C is mild (not nearly singular, and a condition estimate at
// most kLatchMildCondFactor * schur_cond_max); and its culprits: the
// pins whose entry in border.schur's near_null_direction() or dominant_direction() is at least
// kLatchCulpritFrac of that direction's largest, or every pin when either cannot be read (an
// exactly singular C). Counted border_latches_cap / border_latches_conditioning.
void take_latch(const WorkingSet &ws, BorderState &border, QpCounters &counters,
                const QpOptions &opts, bool rebuilt);

// The face the elimination path'S `kkt` CURRENTLY HOLDS. Captured where
// solve_eqp factorizes, read at the verdict site so the face refinement can
// REUSE that factorization instead of buying its own.
//
// The key follows the factor, and both halves are necessary: WHICH SYSTEM was
// factorized (the elimination partition and the working rows, both recorded
// WHOLE rather than as counts, since refresh_shifts adds rows and drop_worst
// removes them without changing n) and WHICH FACTORIZATION `kkt` is holding now
// (the factor's own (session_id, epoch), which it advances inside its own
// factorize path, so every writer is covered by construction rather than by an
// enumerated list).
//
// `factorized` is the entry condition, not part of the signature: it is true
// only on an iteration whose candidate came from solve_eqp on THIS `kkt`. A
// bordered candidate leaves it false, and so does solve_eqp's
// empty-reduced-system short-circuit.
struct EliminatedFace {
    bool factorized = false;
    std::uint64_t session_id = 0;
    std::uint64_t epoch = 0;
    std::vector<BoundState> bound_state;
    std::vector<Index> rows;

    // Assignment reuses the vectors' capacity, so steady state allocates
    // nothing.
    void capture(const WorkingSet &ws, const detail::KktFactor &kkt) {
        bound_state = ws.bound_state();
        rows = ws.active_ineq();
        session_id = kkt.factor.session_id();
        epoch = kkt.factor.epoch();
        factorized = true;
    }

    bool holds(const WorkingSet &ws, const detail::KktFactor &kkt) const {
        return factorized && session_id == kkt.factor.session_id() && epoch == kkt.factor.epoch() &&
               bound_state == ws.bound_state() && rows == ws.active_ineq();
    }
};

// Hot-start level. The opaque handle behind sqp_warm_state.h's SqpWarmState::hot,
// forward-declared there and DEFINED here: a frozen copy of the
// fingerprint/exit-state members QpEngine::run() tracks per instance, plus
// shared ownership of the BorderState those fingerprints describe.
//
// OWNERSHIP. BorderState wraps a move-only SymmetricFactor by value and is
// itself non-copyable and non-movable; `border_` is a shared_ptr and
// HotState::border is a COPY of it, so the backend session is released exactly
// once and an engine adopting a handle can factorize against it even if the
// producing engine is gone.
//
// Lifetime safety alone does not guarantee the contents still match A HOLDER'S
// FROZEN FINGERPRINT. Two mechanisms close that:
//   - DETACH at a refused-reuse site whose `border_` is shared (a sole-owned
//     object is wiped in place instead, keeping its symbolic analysis reusable)
//     is the LOAD-BEARING fix: the only engine that can write into a SHARED
//     BorderState is one whose own conditions (a)-(e) already passed for it.
//   - The factor's IDENTITY pair plus this engine's own committed copy is
//     DEFENSE-IN-DEPTH: condition (e) compares a frozen pair against a LIVE read
//     on every solve() call, and its usable-numerics conjunct closes the
//     failed-rebuild case. A mismatch degrades to kWarm silently, never a throw.
//
// Concurrency, not sequencing, is what remains unsafe. Same-process only:
// HotState is never serialized.
//
// AFTER AN ELASTIC/SOC RE-SOLVE: an ELASTIC re-solve builds an AUGMENTED K0, so
// a handle emitted right after it silently forfeits kHot for the next major; an
// SOC re-solve shifts only be/bi, so a post-SOC handle remains an ordinary
// (a)-(e)-gated candidate.
struct HotState {
    std::shared_ptr<BorderState> border;
    std::uint64_t structural_hash = 0;
    std::uint64_t values_hash = 0;
    double effective_delta = 0.0;
    double effective_mu = 0.0;
    std::vector<BoundState> exit_bound_state;
    std::vector<Index> exit_active_ineq;
    // The COMMITTED (session_id, epoch) identity of `border`'s factor at
    // emission -- hot_state() emits this engine's own last-committed pair,
    // never a live re-read off the possibly-shared object. Together with
    // `structural_hash` these form hven's (pattern_hash, session_id, epoch)
    // naming triple. Reuse condition (e) -- see QpEngine::run().
    std::uint64_t kkt_session_id = 0;
    std::uint64_t kkt_epoch = 0;

    // The OPTIONS FINGERPRINT of the engine that emitted this handle:
    // options_fingerprint(opts_, threads) over every field of its QpOptions plus
    // the thread count in force (qp_types.h). DISTINCT FROM kkt_session_id
    // above, which names the FACTOR SESSION; this one names the SETTINGS the K0
    // was built under, which conditions (a)-(e) never look at.
    //
    // run() adopts a handle only when this equals the adopting engine's own
    // fingerprint. A rebuilt engine with changed QP or thread options therefore
    // refuses the handle and resolves kWarm by construction -- the values and
    // the working set still come from `seed`, which is independent of `hot`. An
    // identical-options rebuild adopts: it is the same factor object built under
    // the same settings, and refusing it would buy nothing and cost a
    // factorization. A FRESH engine with the same options adopts, which is what
    // every cross-engine kHot pin in the tree relies on.
    std::uint64_t engine_options_hash = 0;
};

// THE TERMINAL CERTIFICATE GATE's verdict (QpEngine::terminal_certificate_gate). `kind` is the
// first half that refused, in the gate's own order; kNone means the bound half, the sign half and
// the row contract held. No data half is read (it is a reading only). The walk-side
// actions (polish revert, gray return, counters, status) belong to the caller. No witness.
enum class CertificateRefusal {
    kNone,
    kBound,        // a structural bound violation
    kSign,         // a wrong-signed multiplier past the sign tolerance
    kRowGrayDefer, // row contract past 1x and the caller asked to defer
};
// THE ENFORCED TERMINAL CERTIFICATE's decision at one would-be kOptimal exit
// (QpEngine::enforce_terminal_certificate). kCertified: the (possibly repaired) point holds and is
// exported. kReturnGray: a gray row the repairs did not close; the walk takes the gray return.
// kRelease: a sign or complementarity failure naming a member; the walk releases it and resumes.
// kRefuse: kNumericalError, the reason on the certificate.
// kInexact: the walk's own answer, its certificate still failing after the
// repairs on a reason whose point is a usable subproblem answer (a gray row, a sign, stationarity,
// complementarity, an unverified second order) -- exported QpStatus::kInexact with the re-priced
// multipliers kept. kRefuse: a structural row, a bound or the row-accuracy cap (kNumericalError).
enum class TerminalCertAction { kCertified, kReturnGray, kRelease, kInexact, kRefuse };
struct TerminalCertBudget {
    Index resolves_left = kCertificateResolveBudget;
    Index releases_left = kCertificateReturnBudget;
    Index multiplier_repairs_left = kCertificateMultiplierRepairBudget;
    bool reread_spent = false;
};
struct TerminalCertOutcome {
    TerminalCertAction action = TerminalCertAction::kRefuse;
    TerminalCertificate cert;     // the reading the decision was made on
    bool release_is_ineq = false; // kRelease: the member named
    Index release_idx = -1;
    double release_violation = 0.0; // kRelease on a sign failure: the wrong-signed magnitude
};
struct TerminalGateVerdict {
    bool holds = false; // holds == (kind == kNone)
    CertificateRefusal kind = CertificateRefusal::kNone;
    double bound_worst = 0.0; // the bound half's reading
    bool signs_hold = true;   // the sign half's reading
    bool row_gray = false;    // the row contract read past 1x (not deferred)
};

/// @brief A field-wise hash of the options a QpEngine was built under, plus the
///        thread count in force.
///
/// WHY IT EXISTS. A hot handle (`SqpWarmStart::hot`, detail/qp/walk/walk_engine.h's
/// HotState) carries a factorized K0 across engines. The reuse conditions
/// (a)-(e) fingerprint the PROBLEM (the structural and value hashes, the
/// effective delta/mu, the working set) and the FACTOR OBJECT (its
/// (session_id, epoch) pair and its usable inertia) -- and nothing among them
/// fingerprints the ENGINE OPTIONS the K0 was built under. An engine with a
/// different `max_schur_border_dimension`, a different `working_set_algebra` or a different pivot
/// regularization would adopt a matching handle and reuse a factorization built
/// for other settings. This value closes that gap: `hot_state()` stamps it and
/// `run()` adopts only a handle whose stamp equals the adopting engine's own.
///
/// EVERY FIELD OF QpOptions IS COVERED -- all twelve (primal_regularization,
/// dual_regularization, feasibility_tol, optimality_tol, max_iterations,
/// max_schur_border_dimension, schur_condition_max, working_set_algebra,
/// trust_region_radius, independent_working_set, hessian_known_convex; the last is folded only
/// when set, so a default value hashes as it did before the field existed; the witness reading's
/// switch, folded the same way until it moved, is now an experimental key and is folded with every
/// resolved experimental member; the five degeneracy-experiment switches, folded the same way until
/// they were removed, and the exact-face-step converged_refinement and strict_row_certificate,
/// folded so until they became experimental keys)
/// -- because a field left out is a hole of exactly the kind above.
/// Add a field to QpOptions and you add it here; the field-coverage test in
/// tests/solver/test_options.cpp flips each one alone and requires the hash to
/// move.
///
/// PADDING-SAFE: a field-wise mix, never a byte hash over the struct, so
/// padding bytes cannot make two equal values hash differently.
///
/// DOUBLES ARE HASHED BY THEIR BIT PATTERN, so +0.0 and -0.0 hash differently
/// and a NaN hashes as whatever NaN it is. That is the conservative direction
/// for a REUSE gate: a spurious mismatch costs a factorization, a spurious match
/// would reuse the wrong one.
///
/// @param opts    The engine's stored options.
/// @param experimental The engine's resolved experimental options: every member is folded, in
///                id order, as the triple (id, type code, value bits), so two different members
///                set to the same value hash differently.
/// @param threads The thread count in force for the engine's factor paths.
///                Folded into the hash, so a handle built under one thread
///                count is not adopted under another.
/// @return The fingerprint. Never meaningful across processes: it is compared
///         only between engines in one process, exactly like HotState itself.
std::uint64_t options_fingerprint(const QpOptions &opts, const QpExperimental &experimental,
                                  int threads);

class QpEngine {
  public:
    // `threads` is the thread count in force for this engine's factor paths --
    // SqpSolver passes SqpOptions::common.threads. This engine
    // both CARRIES it (it is folded into the options fingerprint a hot handle is
    // keyed on -- qp_types.h's options_fingerprint) and APPLIES it: K0's factor
    // takes it here, and run()/refine_on_face()/
    // refine_eliminated_face_for_verdict()'s temporary and fallback factors take
    // it at their own construction. 0 means "leave the backend's own default
    // alone".
    //
    // `dense` is the dense-arm policy every factor this engine builds takes. A
    // policy other than kNever is folded into the hot-handle key, with
    // kAuto's threshold, so two engines that could select different
    // arms for one pattern never share a K0; kNever leaves the key as
    // options_fingerprint(opts, threads) has always made it. Neither `threads`
    // nor `dense` has a default: every construction states both.
    //
    // `experimental` is the engine's resolved experimental configuration (the QP-layer keys of
    // `SqpOptions::experimental`, resolved once by the driver). It has no default argument, so
    // every construction site states it; a QP-level test builds one directly
    // (`QpExperimental{...}`). It is folded into the hot-handle key.
    explicit QpEngine(const QpOptions &opts, int threads, hven::linear::DensePolicy dense,
                      const QpExperimental &experimental)
        : opts_(opts), experimental_(experimental), threads_(threads), dense_policy_(dense),
          options_hash_(engine_fingerprint(opts, experimental, threads, dense)),
          border_(std::make_shared<BorderState>(threads, dense)) {}

    // The resolved experimental configuration this engine was built with.
    const QpExperimental &experimental() const noexcept { return experimental_; }

    // THE LIVE K0 FACTOR'S OWN COUNT, read through to the backend session --
    // NOT the carried `threads_` this engine was built with. The
    // two agree by construction on an engine solving through its own border,
    // and tests/solver/test_threads.cpp asserts they do; they are nonetheless
    // different facts, and this accessor exists to make the FACTOR's answer
    // observable at the boundary. After a hot handle is adopted, `border_`
    // is the PRODUCING engine's BorderState -- adoption requires an equal
    // options fingerprint, which folds `threads`, so the answer still agrees.
    int num_threads() const noexcept { return border_->kkt.factor.threads(); }

    // The thread count this engine was BUILT with -- the value hashed into
    // options_hash_. Distinct from num_threads() above; see it.
    int carried_num_threads() const noexcept { return threads_; }

    // The dense-arm policy this engine's factors are built with.
    hven::linear::DensePolicy dense_policy() const noexcept { return dense_policy_; }

    // options_fingerprint(opts, threads), with a policy other than kNever mixed in,
    // and under kAuto the threshold the factors select by (sqp_kkt_options'), so
    // the key names the arm every pattern takes.
    static std::uint64_t engine_fingerprint(const QpOptions &opts,
                                            const QpExperimental &experimental, int threads,
                                            hven::linear::DensePolicy dense) {
        const std::uint64_t h = options_fingerprint(opts, experimental, threads);
        if (dense == hven::linear::DensePolicy::kNever) {
            return h;
        }
        const std::uint64_t policy =
            h ^ (0x9E3779B97F4A7C15ULL * (static_cast<std::uint64_t>(dense) + 1));
        const std::optional<Index> threshold = sqp_kkt_options(threads, dense).max_dense_dimension;
        if (!threshold) {
            return policy;
        }
        return policy ^ (0xC2B2AE3D27D4EB4FULL * (static_cast<std::uint64_t>(*threshold) + 1));
    }

    // Attach a ledger for instrumentation (nullptr = off, default off).
    // Emits one SolveRecord per solve() call with the given label prefix
    // and a per-solve counter appended. If solve() throws (e.g., from
    // qp.validate() or KKT factorization failure), no record is emitted
    // and solve_counter_ is not incremented, so the next successful solve
    // gets the same label it would have received if the failed solve had not
    // been attempted.
    void attach_ledger(Ledger *ledger, std::string label_prefix);

    // The QP dump (qp_dump_writer.h), off by default: a qualifying solve writes one file named by
    // the tag set before it; every walk solve resets the tag's site. The tag is per-call state of a
    // logically const solve, like the hot-start cache.
    void set_dump(QpDumpConfig cfg) { dump_ = std::move(cfg); }
    // The dump of a solve that another engine has made (the SQP's active-set kernel), if this
    // engine's configuration asks for one, under its tag. The caller sets `qp`, `overrides`,
    // `seed`, `status`, `counters`, `x_final` and `certificate`; the rest is filled in here. The
    // options written are this engine's, with the radius of `overrides` and `convex` as
    // hessian_known_convex: what the other engine had.
    void dump_foreign_solve(QpDumpSolve s, bool convex) const;
    bool dump_enabled() const noexcept { return dump_.enabled(); }
    void set_dump_tag(QpDumpTag tag) const { dump_tag_ = std::move(tag); }
    void set_dump_site(std::string site) const { dump_tag_.site = std::move(site); }
    const QpDumpTag &dump_tag() const noexcept { return dump_tag_; }

    // The per-solve record counter this engine has reached, and the way to hand
    // it to a REPLACEMENT engine. Exists for exactly one caller: SqpSolver::
    // set_options(), whose transactional rebuild throws this engine away. The
    // labels are a per-driver sequence, not a per-engine one, so a rebuild that
    // let the counter restart would put a second `<prefix>_qp_0` in a ledger
    // that already holds one. Not otherwise part of the engine's surface.
    Index solve_counter() const noexcept { return solve_counter_; }
    void adopt_solve_counter(Index n) noexcept { solve_counter_ = n; }

    // BOUNDARY VALIDATION (every solve() overload; refine_on_face the problem and options parts).
    // Each throws std::invalid_argument, naming the argument, index and value, before any work:
    //   - the problem: QpProblem::validate (shapes, H upper triangle, infinite_bound > 0) and
    //     QpProblem::validate_values (every stored H/Ae/Ai entry and every g/be/bi entry finite;
    //     no NaN bound, no lower bound at +inf, no upper bound at -inf);
    //   - the options this engine reads, on their documented domains: feasibility_tol and
    //     optimality_tol finite and > 0; schur_condition_max finite and >= 1;
    //     max_schur_border_dimension >= 0; working_set_algebra an enumerator; max_iterations
    //     empty or >= 1; trust_region_radius >= 0 or +inf; the EFFECTIVE primal and dual
    //     regularization (the override when given, else the stored field) finite and >= 0;
    //     QpSolveOverrides' own domains (qp_solve_overrides.h);
    //   - the seed, where it is read: seed.x finite and seed.bound_state enumerators, each
    //     checked only when its size matches the problem (a block of another size is not read:
    //     a cold start for that block). The seed's multipliers are never read.
    // LEGAL, not refused: absent sides (+-inf or beyond infinite_bound), a fixed variable, crossed
    // finite bounds (the solve reports kInfeasible), explicit zeros and an uncompressed matrix.
    // PRECONDITIONS, not checked: Eigen's own sparse-storage invariants (sorted inner indices, no
    // duplicates), which only a hand-made raw-storage map can break. The SQP driver satisfies
    // every check above on its own calls: its options validation covers the options, its seeds
    // carry a zeroed point and engine-written bound states, and its subproblem screen
    // (sqp_evaluation.cpp, subproblem_admissible: the data, the box and, under the quasi-Newton
    // lift, the lifted problem) runs on every problem it hands an engine -- each major's
    // subproblem, where a refused one ends the solve kNumericalError (or rolls the step back), and
    // each problem derived from it afterwards (an elastic rung, a second-order correction), where a
    // refused one fails as a kernel's kNumericalError answer does on that route. The checks are
    // redundant there; their cost is one pass over the stored entries per call.
    //
    // Cold start from clamp(0, l, u) with an empty working set. Forwards a
    // default-constructed QpSolveOverrides, which resolves to every opts_
    // value unchanged -- see qp_types.h's QpSolveOverrides and the header
    // contract's PER-SOLVE RADIUS VARIATION note.
    QpSolution solve(const QpProblem &qp) const;

    // Warm start from `seed`'s point and working set. Same
    // default-overrides forwarding as above.
    QpSolution solve(const QpProblem &qp, const QpSolution &seed) const;

    // Cold start with a per-solve override of tr_radius/primal_delta/
    // dual_mu (see qp_types.h's QpSolveOverrides). Resolved once, at the top of
    // run(), into the effective values every read site in walk_engine.cpp actually
    // consults.
    QpSolution solve(const QpProblem &qp, const QpSolveOverrides &overrides) const;

    // Warm start with a per-solve override, combining both of the above.
    QpSolution solve(const QpProblem &qp, const QpSolution &seed,
                     const QpSolveOverrides &overrides) const;

    // Warm start with a per-solve override AND a hot handle
    // (SqpWarmState::hot) from a PRIOR solve -- typically on a DIFFERENT
    // QpEngine instance -- offered for THIS engine to adopt as its own
    // border-mode cache if it does not already have a valid one (see run()'s
    // ADOPT AN EXTERNAL HOT HANDLE step). `hot` may be null (falls back to
    // the 3-arg overload exactly) or stale/foreign: the engine's own
    // reuse-eligibility conditions (a)-(e) are the ONLY gate on whether
    // adopting it skips a factorization, and a mismatch silently costs the
    // ordinary rebuild.
    QpSolution solve(const QpProblem &qp, const QpSolution &seed, const QpSolveOverrides &overrides,
                     const std::shared_ptr<const HotState> &hot) const;

    // A shared, opaque snapshot of this engine's CURRENTLY valid border-mode
    // cache -- what sqp_warm_state.h's make_warm_start attaches to
    // SqpWarmState::hot on every exit. Returns nullptr whenever border_valid_ is
    // false: no solve() on this instance has yet ended kOptimal, or
    // ws_algebra == kRefactorize.
    //
    // Emits this engine's own COMMITTED (session_id, epoch) pair, NEVER a LIVE
    // read off the possibly-shared object: the live pair would mint a
    // SELF-CONSISTENT FORGED HANDLE whose fingerprints describe this engine's
    // last problem but whose identity matches the object's current,
    // foreign-mutated state, so a later adopter's condition (e) would pass on
    // an object this engine never certified.
    std::shared_ptr<const HotState> hot_state() const;

    // The last solve's answer was REFUSED by its caller (the SQP driver's answer guard,
    // qp_inexact_acceptance.h): this engine's border-mode cache is left as a failed exit leaves
    // it -- not trustworthy (border_valid_ false), so hot_state() is null and the next solve()
    // reuses no factorization from it, exactly as after its own kNumericalError exit.
    void invalidate_hot_state() const noexcept { border_valid_ = false; }

    // The last solve ended in an exception its caller answers as a failed solve (the SQP driver's
    // inner boundary, inner_boundary.h). Such a solve stopped at an arbitrary place, so
    // nothing it may have touched is kept: the border-mode cache and its factor are replaced by
    // empty ones and the dump tag is back at its default. The next solve() is cold.
    void discard_state() const;

    // Tier 3: exact refinement on an externally identified face.
    //
    // ONE exact equality-constrained solve on the face `face` names, plus this
    // engine's ordinary iterative-refinement step -- `solve_eqp`, reached
    // WITHOUT a walk. A kernel that IDENTIFIES an active set to its own
    // tolerance hands that set here and gets back the point the set determines
    // EXACTLY, where an FB kernel bounds its own complementarity only by
    // `fb_tol * ||lambda||inf`.
    //
    // GATED: the refined point must be a legal answer to the SUBPROBLEM --
    //   finite, inside the real box, inside the trust region, and satisfying
    //   every inequality row NOT on the face to the row-scaled feasibility
    //   tolerance. On failure this function REFUSES and the caller keeps the
    //   certificate it already had.
    // NOT GATED HERE: the sign of the refined multipliers. The face is the
    //   CALLER's; this function re-solves it exactly and does not re-judge it.
    //   The terminal certificate below reads the signs, on the QP as posed: a
    //   column the caller reports trust-region-pinned is held fixed for the
    //   solve but read at its effective bound (box intersected with the
    //   window), so its distance from that bound and the sign of its price
    //   are certified like any other active bound's.
    //
    // The rank pre-screen runs before anything is factorized: a face with more
    // equality rows than free variables cannot be a regular face and is refused
    // there. Numerical singularity is caught one step later by the inertia gate.
    //
    // Cost and state. `out.counters` reports only what this call paid (at most
    // one factorization). Nothing persistent is touched.
    //
    // THE OUTCOME, the walk's own vocabulary: kOptimal -- the face's answer
    // passed the terminal certificate; kInexact -- the face solved, its answer is finite, legal and
    // stationary on the face, but the certificate fails on a gray row, a sign, stationarity or
    // complementarity (`out` then carries that answer with its re-priced multipliers and the
    // reading on `out.certificate`; the CALLER decides whether it is a usable step);
    // kNumericalError
    // -- no usable answer (a face this function cannot read or solve, an off-box or row-violating
    // answer, a structural row, a bound or the row-accuracy cap). On kNumericalError `out` is
    // `face` verbatim, with this call's own cost and reading.
    //
    // Public-API precondition: the trust-region gate assumes its window is
    // centred at `clamp(0, l, u)`, which holds today only because every seeding
    // site zeroes `seed.x` first. This function takes no centre parameter and
    // does NOT validate that assumption.
    //
    // Validation: the problem and the options as solve() validates them (BOUNDARY VALIDATION
    // above), throwing std::invalid_argument that names refine_on_face, both before the face is
    // read. The FACE is not refused by a throw: a face of the wrong size or with a non-finite x is
    // returned kNumericalError (the face is the caller's and unreadable, not malformed input to
    // this call), an out-of-range bound_state entry reads as kFree, and a tr_active of the wrong
    // size is not read.
    QpStatus refine_on_face(const QpProblem &qp_in, const QpSolution &face,
                            const QpSolveOverrides &overrides, QpSolution &out) const;

    /// The SQP driver's stop flag for this engine's minor-loop poll
    /// (detail/core/stop_poll.h), or nullptr: no poll. Not owned; the driver clears
    /// it before the flag's owner can go away. A requested stop leaves the solve
    /// through its iteration-budget exit, and the driver discards that answer.
    void set_stop_flag(const std::atomic<bool> *flag) noexcept { stop_flag_ = flag; }
    const std::atomic<bool> *stop_flag() const noexcept { return stop_flag_; }

    // THE TERMINAL CERTIFICATE GATE: the walk's complete kOptimal certification sequence on an
    // exported point -- bound half, sign half, the row contract (worst_row_ratio, 1x) --
    // stopping at the first that refuses. It reads NO data half
    // (certificate_reading / certificate_data_half_holds are reading functions only).
    // Judges only: it changes no state and returns no witness. With `defer_on_row_gray` a row
    // ratio past 1x returns kRowGrayDefer (the caller takes a gray return); without, it is
    // recorded in `row_gray` and the point holds. The HVEN_TESTING seams stay at the call site.
    // (ai_row_norm1 / ae_row_norm1: the rows' 1-norms, as worst_row_ratio's.)
    // PRECONDITION, not validated: its inputs are a walk's own (a validated problem, an iterate,
    // its working set and multipliers sized to the problem); it is a judge called at every
    // would-be kOptimal exit, and a caller outside the walk owns that agreement.
    detail::TerminalGateVerdict
    terminal_certificate_gate(const QpProblem &qp, const WorkingSet &ws, const Vec &x,
                              const Vec &lambda_e, const Vec &lambda_i, const Vec &z,
                              const Vec &ai_row_norm1, const Vec &ae_row_norm1,
                              bool defer_on_row_gray, const QpOptions &opts) const;

  private:
    // A PIN TAKEN DIRECTLY: probe_inertia is private, and the test that
    // reads the face it leaves behind needs a name here. Declared only, defined
    // in the test -- assembly_eval_seam.h's convention, no shipped surface.
    friend struct QpEngineTestAccess;

    /// @brief Resolve one call's QpSolveOverrides against `opts` into the
    ///     effective tr_radius/primal_delta/dual_mu values every read site in
    ///     walk_engine.cpp consults from that point on. Shared with run() so
    ///     refine_on_face() cannot resolve them differently.
    /// @param opts the engine's QpOptions; every other field (feas_tol,
    ///     opt_tol, max_iter, schur_cap, schur_cond_max, ws_algebra) is
    ///     carried through unchanged.
    /// @param overrides per-solve overrides (qp_types.h's QpSolveOverrides
    ///     sentinel convention: tr_radius disables at +inf; primal_delta/
    ///     dual_mu are overridden only by a value >= 0, and 0 is what
    ///     disables the regularization -- a negative override means "use
    ///     the stored field" instead).
    /// @return effective QpOptions, safe to pass anywhere a whole QpOptions
    ///     is expected.
    /// @throws std::invalid_argument if overrides.tr_radius is NaN or
    ///     negative; or, at the +inf sentinel, if the stored opts.tr_radius
    ///     is NaN or negative. Also thrown if overrides.primal_delta or
    ///     overrides.dual_mu is NaN; or, at either field's negative
    ///     sentinel, if the corresponding stored opts field is NaN or
    ///     negative. The domain enforced throughout is NOT NaN and >= 0.
    /// @param entry The public entry resolving them (QpEngine::solve or
    ///     QpEngine::refine_on_face), named first in every refusal.
    QpOptions resolve_effective_options(const QpOptions &opts, const QpSolveOverrides &overrides,
                                        const char *entry) const;

    // What the ratio test found blocking, or kNone.
    enum class BlockKind { kNone, kIneq, kBound };

    // What the drop rule last released. Section 4c's ride needs it to choose
    // the ride's SIGN; `active` is what ARMS the curvature check -- true for
    // exactly the one iteration that follows a drop. `from` is meaningful for
    // bound drops only.
    struct DropRecord {
        bool active = false;
        bool is_ineq = false;
        Index idx = -1;
        BoundState from = BoundState::kFree;
        // The drop's own Dantzig violation (> opt_tol): the predicted slope along
        // d is violation * dropped_directional(d) (4c, THE FLAT FACE).
        double violation = 0.0;
    };

    // What one attempt at section 4c's ride did.
    enum class RideOutcome {
        kStepped,          // moved to a blocker, which joined the working set
        kUnbounded,        // nothing blocks: the QP is unbounded along the ride
        kVetoed,           // the direction is not ridable: ride_stays_in_working_set
                           // or ride_sign refused it (section 4c, THE DECLINED RIDE)
        kDependentBlocker, // the ride's first blocker tested dependent on the
                           // pass's factor; nothing mutated, RideBlocker says
                           // what blocks (section 4c, THE DECLINED RIDE)
        kDeclined,         // HVEN_TESTING arms only: the caller falls back to the
                           // ordinary step
    };

    // The blocker section 4c's ride found. On kDependentBlocker the ride did NOT
    // admit it and the add site's rule decides it along `dir`, uncapped. On
    // kStepped the ride admitted it already, and `dir` is left empty: what the
    // caller needs there is the MOTION the ride made (4c, FINITENESS).
    struct RideBlocker {
        BlockKind kind = BlockKind::kNone;
        Index idx = -1;
        BoundState state = BoundState::kFree;
        double alpha = 0.0;
        // alpha * ||dir||inf -- the quantity the ordinary add path tests against
        // step_tol to decide whether the iterate moved.
        double dx_inf = 0.0;
        Vec dir;
        detail::DepTest test;
    };

    // Per-solve bookkeeping for section 4b's ZERO-MULTIPLIER PROBE: the order
    // in which the working set's current members joined it (the probe tries
    // the most recently added first), and the anti-cycling exemption set.
    //
    // ADDITION ORDER IS KEPT BY RESCAN, not by instrumenting the mutation
    // sites: WorkingSet stores active_ineq_ sorted and bound_state_ by index,
    // so neither carries insertion order, and `ws` is mutated from six places.
    // refresh() stamps a monotone sequence number on every member that was not
    // there last time, at one O(n + mi) pass per major iteration, and cannot
    // go stale when a seventh mutation site appears. Entries that leave lose
    // their number; members appearing together are numbered in index order; a
    // bound that merely switches SIDE keeps its number.
    //
    // THE EXEMPTION SETS bound the probe: a constraint whose tentative drop
    // was made real is exempt for the rest of the solve, so at most n + mi
    // probe-driven DROPS happen per solve (not a bound on the number of
    // PROBES). Keyed by constraint identity -- for a bound, the VARIABLE and
    // not the side it was pinned at; see probe_zero_multiplier_drops.
    struct ProbeState {
        std::vector<Index> bound_seq; // per variable, -1 == not in the working set
        std::vector<Index> ineq_seq;  // per Ai row,   -1 == not in the working set
        std::vector<bool> bound_exempt;
        std::vector<bool> ineq_exempt;
        Index next = 0;

        ProbeState(Index n, Index mi)
            : bound_seq(static_cast<std::size_t>(n), -1),
              ineq_seq(static_cast<std::size_t>(mi), -1),
              bound_exempt(static_cast<std::size_t>(n), false),
              ineq_exempt(static_cast<std::size_t>(mi), false) {}

        // Numbers bounds before rows within a single call. That tie-break is
        // arbitrary but deterministic, and it is only ever exercised when one
        // iteration adds several members at once (refresh_shifts can).
        void refresh(const WorkingSet &ws) {
            const std::vector<BoundState> &bs = ws.bound_state();
            for (std::size_t i = 0; i < bs.size(); ++i) {
                if (bs[i] == BoundState::kFree) {
                    bound_seq[i] = -1;
                } else if (bound_seq[i] < 0) {
                    bound_seq[i] = next++;
                }
            }
            // Linear merge against the SORTED active_ineq list: a row still in
            // it keeps whatever number it had, a row that left loses its.
            const std::vector<Index> &aw = ws.active_ineq();
            std::size_t k = 0;
            for (std::size_t j = 0; j < ineq_seq.size(); ++j) {
                const bool live = k < aw.size() && aw[k] == static_cast<Index>(j);
                if (!live) {
                    ineq_seq[j] = -1;
                    continue;
                }
                ++k;
                if (ineq_seq[j] < 0) {
                    ineq_seq[j] = next++;
                }
            }
        }
    };

    QpSolution run(const QpProblem &qp_in, const QpSolution *seed, bool warm,
                   const QpSolveOverrides &overrides,
                   const std::shared_ptr<const HotState> &hot = nullptr) const;

    // Step 1a: the START CENTER -- the clamped seed primal, plus kFixed
    // detection. NO seeded bound-state hint is materialized here; that is
    // step 1b (ingest_seed_working_set), and the SPLIT IS LOAD-BEARING:
    // section 6 computes the trust-region window about this x, so a seeded
    // kAtLower/kAtUpper hint applied first would overwrite x with its BOUND
    // and make that bound the window's own center, letting the returned step
    // violate the radius. A caller cannot defend against that by zeroing
    // seed.x, because the zero is exactly what the hint overwrites.
    static Vec start_center(const QpProblem &qp, const QpSolution *seed, WorkingSet &ws);

    // Step 1b: ingest the seed's WORKING SET -- bound-state hints and active
    // inequality rows -- against the EFFECTIVE bounds, i.e. after section 6
    // has computed the trust-region window about start_center's x.
    //
    // THE WINDOW-CONSISTENCY RULE. A seeded bound hint is honoured only if the
    // bound it names lies INSIDE [qp_eff.lower(i), qp_eff.upper(i)]. A hint
    // outside is DROPPED: index i arrives kFree and the loop re-derives its
    // activity like any other variable. Honouring it instead would place x
    // outside the very window this solve was asked to respect. A hint INSIDE
    // the window is honoured exactly as before -- the common warm-chain case,
    // since a carried seed.x centers the window on itself.
    //
    // The pin materializes the REAL bound value (qp_real), not the effective
    // one -- the same number whenever the test above passes.
    static void ingest_seed_working_set(const QpProblem &qp_real, const QpProblem &qp_eff,
                                        const QpSolution *seed, WorkingSet &ws, Vec &x);

    // Recompute Ai*x and the homotopy shifts from the CURRENT x, clamping
    // negligible violations to zero, and make sure every still-shifted row is
    // in the working set (that is what drives its shift down).
    //
    // The clamp is scale-aware on purpose: a bare absolute feas_tol makes a
    // converged solve look like a live homotopy shift and so reports
    // kInfeasible on a feasible problem. Ai_j . x is a sum of terms of size
    // ~ ||Ai_j||_1 * ||x||_inf cancelling to ~0 on an active row, and
    // assemble_kkt puts -dual_mu on each constraint row's diagonal, so a
    // working row's residual has an irreducible dual_mu * |lam_j| footprint
    // (rows outside the working set carry lam_j == 0 and get no allowance).
    // The allowance is CAPPED (kInfeasibilityAbsorbTol) so it cannot absorb a
    // genuine contradiction -- see row_tolerance().
    // `opts` is the EFFECTIVE options this solve resolved (run()'s
    // `eff_opts`), since dual_mu can vary per solve via QpSolveOverrides.

    // OBSERVATION ONLY. Which constraints this solve has EVER admitted, so
    // QpCounters::diagnostics.distinct_{ineq,bound}_added can report re-discovery
    // directly. Written once per FIRST admission and read by nothing.

    // OBSERVATION ONLY. Which constraints this solve has EVER admitted, so
    // QpCounters::diagnostics.distinct_{ineq,bound}_added can report re-discovery
    // directly. Two byte vectors, written once per FIRST admission of each
    // constraint and read by nothing.
    struct WalkSeen {
        std::vector<std::uint8_t> ineq;
        std::vector<std::uint8_t> bound;
        // Rows the independence re-check removed as dependent shift adds;
        // refresh_shifts skips them until the next drop clears the set.
        std::vector<std::uint8_t> shift_refused;
        // THE ZERO-MOTION RE-ENTRY RULE's point memory (independent_working_set
        // only; empty otherwise), cleared whenever the iterate moves. A
        // constraint released here that re-enters here is drop-exempt until
        // the iterate moves; members that entered here are not exchanged out
        // by a step that does not move. `pt_events` counts releases and re-entries at this point,
        // capped at 2(n + mi + pt_repair_rereleases): the dead-end rank repair may release a
        // member already released (and re-entered) here, and each such re-release is one of the
        // per-solve kRankRepairBudget repairs' releases, not a cycle. `pt_touched`: row j as j,
        // bound i as -(i + 1).
        std::vector<std::uint8_t> pt_ineq;
        std::vector<std::uint8_t> pt_bound;
        std::vector<Index> pt_touched;
        Index pt_events = 0;
        Index pt_repair_rereleases = 0;
        // The data perturbation's near-tie inputs (degeneracy_band.h), set when THE CYCLE-PROOF
        // MEMORY's first cycle event arms the perturbation.
        detail::BandState band;
        // The data perturbation (degeneracy_band.h): the lazily perturbed data. Inert until armed
        // by THE CYCLE-PROOF MEMORY's first cycle event.
        detail::PerturbState perturb;
        // THE CYCLE-PROOF MEMORY (section 4): the level (objective, row level) the point memory
        // was last cleared at (+inf: the next moving step clears it), the moving steps taken so far
        // (the working-set history's stamp), and the least-index drop its first cycle event arms.
        double pt_anchor = std::numeric_limits<double>::infinity();
        double pt_anchor_rows = std::numeric_limits<double>::infinity();
        Index pt_moves = 0;
        bool cycle_least_index = false;
    };

    static constexpr std::uint8_t kPtReleased = 1;
    static constexpr std::uint8_t kPtEntered = 2;
    static constexpr std::uint8_t kPtExempt = 4;
    // A deferred add the re-check removed as dependent here:
    // not re-admitted at this point on an undecided test.
    static constexpr std::uint8_t kPtKnownDependent = 8;
    // A drop undone on ride_sign's veto here: its multiplier is below the
    // resolution of the slope it was supposed to predict, so it does not count
    // as exhausted (4c, THE FLAT FACE).
    static constexpr std::uint8_t kPtNoise = 16;

    static std::uint8_t pt_flags(const WalkSeen &seen, bool is_ineq, Index idx);
    static void pt_mark(WalkSeen &seen, bool is_ineq, Index idx, std::uint8_t flag);
    static void pt_clear(WalkSeen &seen);
    // A release at this point (drop, probe drop, exchange, detector removal).
    static void pt_release(WalkSeen &seen, bool is_ineq, Index idx);
    // An admission at this point; a re-entry of a released constraint is made
    // drop-exempt and counted. Returns true on a re-entry.
    static bool pt_admit(WalkSeen &seen, QpCounters &counters, bool is_ineq, Index idx);

    static void mark_ineq_seen(WalkSeen &seen, QpCounters &counters, Index j);

    static void mark_bound_seen(WalkSeen &seen, QpCounters &counters, Index i);

    void refresh_shifts(const QpProblem &qp, const Vec &x, const Vec &ai_row_norm1,
                        const Vec &lambda_i, WorkingSet &ws, Vec &Aix, Vec &shift,
                        QpCounters &counters, WalkSeen &seen, const QpOptions &opts) const;

    // Feasibility tolerance for one constraint row (equality or inequality),
    // combining the two effects described above refresh_shifts: the row's own
    // magnitude, and the regularization's irreducible dual_mu*|lambda|
    // footprint -- the latter capped at kInfeasibilityAbsorbTol * row_scale
    // so a contradiction cannot fund its own tolerance.
    double row_tolerance(double row_scale, double lambda, const QpOptions &opts) const;

    // THE ASCENT GUARD's precondition (4c): every equality row and every working
    // inequality row met at x within row_tolerance -- the iterate stands ON its face, so
    // the EQP step has no row-restoring part to excuse an ascent.
    bool iterate_meets_working_face(const QpProblem &qp, const WorkingSet &ws, const Vec &x,
                                    const Vec &Aix, const Vec &ai_row_norm1, const Vec &lambda_i,
                                    const Vec &ae_row_norm1, const Vec &lambda_e,
                                    const QpOptions &opts) const;

    // THE STAGNATION READING's row measure over the equality rows and the working inequality rows
    // at x (Aix = Ai x; pinned columns sit on their bounds exactly): the largest |residual|, and
    // the largest in units of its row's floor row_tolerance(row_scale, 0) (<= 1: the rows are met).
    struct WorkingRowResidual {
        double largest = 0.0;
        double in_floor_units = 0.0;
    };
    WorkingRowResidual working_row_residual(const QpProblem &qp, const WorkingSet &ws, const Vec &x,
                                            const Vec &Aix, const Vec &ai_row_norm1,
                                            const Vec &ae_row_norm1, const QpOptions &opts) const;

    // Is a single row's violation evidence of infeasibility, rather than the
    // regularized solve's own noise? Iff it clears the row's tolerance by
    // kInfeasibilityMarginFactor. Evidence, not a verdict: what decides is
    // downstream -- the verdict-site and mu-free refinements re-solve a
    // footprint a consistent row can shed, and kInfeasible needs a verified
    // Farkas certificate (kNumericalError without one).
    //
    // No footprint-ratio condition: capped like row_tolerance's footprint term it is
    // implied by the margin, so the margin test alone decides
    // (docs/notes/data/2026-11-m8-walk-cap/).
    bool violation_is_structural(double v, double row_scale, double lambda,
                                 const QpOptions &opts) const;

    // Largest violation across BOTH constraint blocks that qualifies as
    // structural, or 0 if every violation is explainable as solver noise. The
    // shift machinery only watches inequalities, so without the equality half
    // an inconsistent equality block would be reported kOptimal.
    double worst_structural_violation(const QpProblem &qp, const Vec &x, const Vec &Aix,
                                      const Vec &ai_row_norm1, const Vec &lambda_i,
                                      const Vec &ae_row_norm1, const Vec &lambda_e,
                                      const QpOptions &opts) const;

    // kOptimal's row contract: the largest |residual| / row_tolerance over every
    // equality row and every WORKING inequality row (row_scale and lambda as
    // worst_structural_violation's). <= 1 is the promise; the 10x margin above is
    // the infeasibility classifier's alone. 0 with no such rows.
    double worst_row_ratio(const QpProblem &qp, const WorkingSet &ws, const Vec &x,
                           const Vec &ai_row_norm1, const Vec &lambda_i, const Vec &ae_row_norm1,
                           const Vec &lambda_e, const QpOptions &opts) const;

    // The residual the VERDICT-SITE FACE REFINEMENT drives one row to, in that
    // row's own units: the classifier's own threshold,
    // kInfeasibilityMarginFactor * row_tolerance, floored at
    // kVerdictRefineRelFloor * row_scale. Reaching it is exactly what makes
    // the margin test stop calling the row's residual evidence, so the loop asks
    // for the least accuracy that settles the verdict and no more.
    double face_row_target(double row_scale, double lambda, const QpOptions &opts) const;

    // How far outside its target the worst row of the CLOSED WORKING FACE sits
    // -- max |residual| / face_row_target over every equality row and every
    // active inequality row, so 1.0 is the boundary and below it the face is
    // as accurate as the verdict needs. The acceptance test for a refined
    // point: a candidate is adopted only if it strictly lowers this.
    //
    // Rows OUTSIDE the working set are deliberately absent: they are not what
    // the refinement solves, and a genuine violation on one of them must reach
    // the classifier untouched.
    double working_face_measure(const QpProblem &qp, const WorkingSet &ws, const Vec &x,
                                const Vec &Aix, const Vec &ai_row_norm1, const Vec &lambda_i,
                                const Vec &ae_row_norm1, const Vec &lambda_e,
                                const QpOptions &opts) const;

    // THE STEP'S ROW-DRIFT CHECK: does the EQP answer leave a
    // working row the INCOMING iterate was already on?
    //
    // The classical active-set invariant is that a step along the EQP direction
    // keeps every working row met, because the unregularized system has
    // Ae p = 0 on those rows. The DUAL regularization breaks it by exactly its
    // own term: the regularized row block reads Ae p = -dual_mu * lambda, so the
    // step drifts off the row by dual_mu*|lambda|. That is harmless while lambda
    // is O(1) -- it is the footprint row_tolerance() already absorbs -- and it is
    // NOT harmless once the PROXIMAL step's multipliers are O(1/primal_delta),
    // which is what they are on a face whose reduced Hessian is flat: the drift
    // is then O(dual_mu/primal_delta), which is O(1) at the defaults.
    //
    // MEASURED (indefinite_equality_qp, 3 variables, one equality row, the
    // reduced Hessian on the face exactly 0, lambda_e ~ 5e+07): the answer
    // solved its own regularized system to 5.5e-09 -- so the EQP-site residual
    // check, which reads that system, had nothing to say -- and opened the
    // equality row by 0.5, after which the walk spent its whole iteration cap
    // taking full steps on an UNCHANGING working set with the row open,
    // reporting kIterationLimit at a point that is no local minimizer. The base walk's
    // absolute centring prices that face's multipliers at O(primal_delta), so
    // it never saw this.
    //
    // WHAT IS CHECKED, and what makes it silent where it must be: the check
    // speaks ONLY for a CLOSED FACE -- the incoming iterate meets EVERY working
    // row within face_row_target (the classifier's own threshold, which already
    // absorbs an O(1) multiplier's footprint up to kInfeasibilityAbsorbTol) --
    // and it fires when the candidate leaves any of them. Two things follow.
    // On every restoration cell the incoming iterate does NOT meet its rows --
    // that is what makes it a restoration -- so the check says nothing there.
    // And on an INCONSISTENT row set no point meets them all, so the invariant
    // has nothing to defend and the qualifier keeps the check quiet while the
    // walk reaches its verdict. Equality rows and the working inequality rows
    // only, the same set working_face_measure reads, and with the CANDIDATE's
    // own multipliers pricing the target so a stale incumbent cannot widen it.
    //
    // The caller's response is the suspect-stall ladder, for the reason the
    // arithmetic gives: lambda scales as 1/primal_delta on such a face, so one
    // decade more primal_delta is one decade less drift. AND AN EXHAUSTED LADDER
    // IS ADVISORY, exactly as it is for the residual refusal -- section 5 states
    // the rule. MEASURED both ways -- terminal costs `ACOPR57_def`/qp0 its
    // base certificate on both algebras (opt/183 -> num/162, terminal
    // stationarity 1.24); advisory keeps it, still converges
    // `indefinite_equality_qp`, and converts `A0_YORKNET`/qp1 (num/329 ->
    // opt/717, a conversion an earlier polish step cap had given up).
    bool eqp_answer_drifts_off_met_rows(const QpProblem &qp, const WorkingSet &ws, const Vec &x,
                                        const EqpResult &eqp, const Vec &Aix,
                                        const Vec &ai_row_norm1, const Vec &ae_row_norm1,
                                        const QpOptions &opts) const;

    // The verdict-site face refinement (section 5's dead-end classification).
    // Re-forms the live bordered system, refines it against a target expressed
    // in row units rather than the bordered loop's penalty-scaled footprint, and
    // overwrites `x` with the result -- returning true iff it did.
    //
    // On a bordered candidate only (EqpResult::refine_steps > 0), and only at a
    // dead end whose classification would otherwise be kInfeasible; the caller
    // gates on both. An iteration that reached the elimination path is the
    // eliminated twin's: the residue this one removes is the bordering residue.
    //
    // Closed, or nothing: a candidate is adopted only if the face reaches its
    // target and strictly improves on the walk's own point. A refinement that
    // spends its budget with the face still open is not adopted.
    bool refine_face_for_verdict(const QpProblem &qp, const WorkingSet &ws, Vec &x, const Vec &Aix,
                                 const Vec &ai_row_norm1, const Vec &lambda_i,
                                 const Vec &ae_row_norm1, const Vec &lambda_e, BorderState &border,
                                 QpCounters &counters, const QpOptions &opts) const;

    /// @brief `refine_face_for_verdict`'s eliminated twin: same entry
    ///        condition, same target, same closed-or-nothing adoption rule, same
    ///        counter -- reached whenever the candidate came off `solve_eqp`,
    ///        which is every kRefactorize iteration and every border-mode
    ///        iteration served by a fallback or by the latch.
    ///
    /// Cost and state. The twin reuses `kkt` and pays `solve_vec` calls alone
    /// whenever `face` holds -- the live working set matching the captured one
    /// and `kkt`'s factor still standing at the captured (session_id, epoch).
    /// A working-set change between the candidate solve and this call, and a
    /// re-factorization of `kkt` by any other path in between, each break that
    /// and each is caught. On a miss the twin assembles and factorizes its own
    /// KktFactor THROUGH solve_eqp, so it holds the numerics the incumbent's own
    /// procedure leaves (the platform-solve response's in-place retake included,
    /// detail/kkt/kkt_factor.h), charging one `factorizations` and one
    /// `symbolic_analyses` (and any retake to the sparse_*_retakes counters); a
    /// hit charges none of them.
    ///
    /// `face` guards the working set and the factor, not the options: the
    /// effective (primal_delta, dual_mu) are fixed across one iteration, and a
    /// reorder that moved an options change ahead of the verdict site would
    /// break the reuse identity.
    ///
    /// Neither branch declines and neither swallows. On a miss the twin
    /// factorizes a system the walk never solved, and that system can be exactly
    /// singular at a legal setting (`dual_mu = 0`), which MKL Pardiso's default
    /// static pivoting perturbs and reports as success. A BackendError out
    /// of `factorize_checked` here is therefore a genuine backend fault and
    /// propagates, as does the hit branch's `solve_vec`; the attempted
    /// factorization stays charged. Accelerate's behaviour on an exactly
    /// singular KKT is UNOBSERVED.
    ///
    /// A kInfeasible exit returns the refined point when it was adopted, so the
    /// elastic seed, the refusal return and the restoration trial read the
    /// refined point on either path; "closed" is the classifier's own tolerance
    /// and nothing tighter; duals are not refined.
    ///
    /// @param qp            The subproblem.
    /// @param ws            The live working set, which must still match the one
    ///                      `face` captured for the reuse path to be taken.
    /// @param x             The candidate, overwritten iff the refinement is
    ///                      adopted.
    /// @param Aix           `Ai * x` at the candidate.
    /// @param ai_row_norm1  Row 1-norms of `Ai`, for the row-unit target.
    /// @param lambda_i      The inequality multipliers at the candidate.
    /// @param ae_row_norm1  Row 1-norms of `Ae`, for the row-unit target.
    /// @param lambda_e      The equality multipliers at the candidate.
    /// @param kkt           The factor the candidate came off, reused when
    ///                      `face` holds.
    /// @param face          The captured elimination partition and working rows.
    /// @param counters      Charged one `factorizations` and one
    ///                      `symbolic_analyses` on a miss, and neither on a hit.
    /// @param opts          The effective options; `(primal_delta, dual_mu)` are
    ///                      fixed across one iteration.
    /// @return True iff the refined point was adopted.
    /// @throws hven::BackendError propagated from the miss branch's
    ///         factorization, and from the hit branch's `solve_vec`; the
    ///         attempted factorization stays charged.
    bool refine_eliminated_face_for_verdict(const QpProblem &qp, const WorkingSet &ws, Vec &x,
                                            const Vec &Aix, const Vec &ai_row_norm1,
                                            const Vec &lambda_i, const Vec &ae_row_norm1,
                                            const Vec &lambda_e, const detail::KktFactor &kkt,
                                            const EliminatedFace &face, QpCounters &counters,
                                            const QpOptions &opts) const;

    // THE TERMINAL MU-FREE REFINEMENT. At a terminal KKT point whose
    // structural classification would read kInfeasible, the point is the
    // dual_mu-REGULARIZED stationary point of the working face: each working
    // row's residual is dual_mu * lambda_j, and with |lambda| ~ 1e6 that is
    // O(1) -- a violation of the regularized system, not of the QP. The face's
    // EQP is re-solved with dual_mu = 0 on a local bound-eliminated factor
    // (reread_wrong_inertia's path; the pass's factor and border stack are
    // untouched), refined at most kTerminalMuRefineSteps further steps against
    // the unregularized residual, and the refined point is ADOPTED -- x and
    // the multipliers (lambda_e, lambda_i, z re-priced) -- only when it
    // satisfies EVERY row and every bound of `qp` within feas_tol * row_scale
    // (row_scale as worst_structural_violation's; the box as the proximal step's). Otherwise
    // nothing changes and the existing classification stands.
    //
    // mu_footprint_open is the entry test: some working-face row (an equality
    // or an active inequality) carries dual_mu * |lambda_j| > feas_tol *
    // row_scale_j. Below it the regularization cannot explain a residual and
    // the refinement is skipped. The caller enters only at a would-be
    // kInfeasible (worst > 0) with independent_working_set on and dual_mu > 0,
    // so a terminal point that already satisfies the rows never reaches it.
    //
    // Counters: terminal_mu_refines (entries: one factorization each, charged
    // to `factorizations` too), terminal_mu_refine_rescues (adoptions).
    bool mu_footprint_open(const QpProblem &qp, const WorkingSet &ws, const Vec &x,
                           const Vec &ai_row_norm1, const Vec &lambda_i, const Vec &ae_row_norm1,
                           const Vec &lambda_e, const QpOptions &opts) const;
    bool refine_terminal_mu_free(const QpProblem &qp, const WorkingSet &ws, Vec &x, Vec &lambda_e,
                                 Vec &lambda_i, Vec &z, QpCounters &counters,
                                 const QpOptions &opts) const;

    // THE TERMINAL POLISH (section 5 states
    // the rule and why the walk needs it). At a would-be kOptimal exit, the
    // final point is re-solved on its FINAL WORKING SET with the regularization
    // BACKED OUT -- dual_mu = 0 in the system, and the primal delta backed out
    // of the refinement target by kTerminalPolishSteps steps of
    // polish_eqp_unregularized, which is consistent precisely here because the
    // step is going to zero. One local factorization, charged to
    // `terminal_polish_solves` and NOT to `factorizations`
    // (solver_counters.h states the contract at both fields, and the asymmetry
    // with refine_terminal_mu_free, whose factorization IS in `factorizations`),
    // the pass's own factor and border stack untouched.
    //
    // ADOPTED only if the candidate is finite, keeps feasibility (no row and no
    // bound outside feas_tol * row_scale that the incumbent met, and nothing
    // worse than the incumbent), does not WORSEN any of the three KKT residuals
    // -- free-block stationarity, worst row/bound violation, worst
    // complementarity product -- and strictly IMPROVES at least one of them, and
    // if it PASSES THE WALK'S OWN KKT-POINT TEST (section 5) -- its relative
    // stationarity within opt_tol, so the exported point is one the walk itself
    // would certify. Otherwise x and every multiplier are left exactly as they
    // were and the exit is unchanged: the polish can make the answer better and
    // cannot make it worse.
    //
    // `polish_footprint_open` is the entry test, and it is a COST gate, not a
    // correctness one: it asks whether this point has anything a solve could gain
    // -- a complementarity product above kTerminalPolishComplFactor * feas_tol, or
    // a stationarity residual above kTerminalPolishStatFactor * opt_tol. Both
    // constants carry their own calibration; below both there is nothing worth a
    // factorization, and stage 1 is free either way.
    //
    // Counters: terminal_polish_solves (entries), terminal_polish_rejected
    // (candidates not adopted).
    // A third disjunct opens it on any equality or working row past row_tolerance
    // (worst_row_ratio > 1); `row_triggered` reports that disjunct, which floors
    // the acceptance test's stationarity comparison at kTerminalPolishStatFactor *
    // opt_tol (a row-fixing candidate is not refused for stationarity at rounding).
    bool polish_footprint_open(const QpProblem &qp, const WorkingSet &ws, const Vec &x,
                               const Vec &lambda_e, const Vec &lambda_i, const Vec &z,
                               const Vec &ai_row_norm1, const Vec &ae_row_norm1,
                               const QpOptions &opts, bool &row_triggered) const;
    // The acceptance test, shared by both stages: prices `cand`, measures
    // detail::terminal_kkt at it, and ADOPTS (x and all three multiplier blocks)
    // only if the candidate is finite, keeps feasibility, worsens none of the
    // three residuals and strictly improves one. Returns whether it adopted.
    // THE GRAY RETURNS: and only if the candidate's worst_row_ratio, read with its OWN multipliers,
    // is within max(1, the incumbent's ratio read with the incumbent's): a re-priced multiplier set
    // shrinks the dual_mu*|lambda| footprint and can expose a row the incumbent's covered.
    // `require_clean` further demands the candidate's ratio be within 1.
    // `cand_ws` is the working set `cand` was solved on; a candidate is refused unless it equals
    // `ws` (members, order and bound states) and its blocks have ws's sizes.
    bool adopt_polished_candidate(const QpProblem &qp, const WorkingSet &ws, const EqpResult &cand,
                                  const WorkingSet &cand_ws, const detail::TerminalKkt &before,
                                  const QpOptions &opts, bool row_triggered, Vec &x, Vec &lambda_e,
                                  Vec &lambda_i, Vec &z, bool require_clean = false) const;
    // `pass_ws` is the working set `pass_answer` was solved on (stage 1 adopts nothing else).
    bool polish_terminal_point(const QpProblem &qp, const WorkingSet &ws,
                               const EqpResult &pass_answer, const WorkingSet &pass_ws,
                               bool row_triggered, Vec &x, Vec &lambda_e, Vec &lambda_i, Vec &z,
                               QpCounters &counters, const QpOptions &opts) const;

    // Is ||x|| large in a way that only an unbounded direction explains?
    // Bound-relative on purpose: a variable boxed by finite bounds CANNOT run
    // away, and one pinned at a bound demonstrably has not, so only free
    // components that grew toward a non-constraining bound are eligible.
    //
    // "Non-constraining" is measured against the runaway threshold itself
    // rather than QpProblem::infinite_bound: a hand-written "effectively infinite"
    // bound like 1e18 still cannot restrain an artifact sitting at
    // ~1/primal_delta.
    bool is_runaway(const QpProblem &qp, const Vec &x, const WorkingSet &ws,
                    const QpOptions &opts) const;

    static bool in_working(const WorkingSet &ws, Index row);

    // Step 2/4: dispatch on ws_algebra. eliminated_candidate() below is the
    // kRefactorize path; border mode falls back to it whenever bordering is
    // not available or not worth it for an iteration.
    //
    // `verdict` reports the inertia gate's reading of whichever system was
    // ACTUALLY solved (section 4b) -- the bordered K0 or the bound-eliminated
    // K, on either mode. It is an out-parameter rather than a member so the
    // verdict can never outlive the factorization it describes.
    //
    // `x_k` is THE PROXIMAL CENTRE the EQP is solved from -- the pass's own
    // iterate -- and it is threaded, explicitly, through every function on this
    // path down to the two solves (eqp_solve.h states the system). Explicitly,
    // because the centre is part of the system: a reader of any of these
    // signatures can see which point the answer is a step from. The probe and
    // inertia-read call sites pass the same iterate even though only the
    // FACTORIZATION's inertia is read there and the rhs cannot reach it.
    EqpResult eqp_candidate(const QpProblem &qp, const WorkingSet &ws, const Vec &x_k,
                            detail::KktFactor &kkt, EliminatedFace &face, BorderState &border,
                            QpCounters &counters, detail::InertiaVerdict &verdict,
                            const QpOptions &opts) const;

    // One solve_eqp against a freshly assembled+factorized, bound-ELIMINATED
    // KKT system. Short-circuits the empty system (every variable pinned, no
    // equalities, no working rows), which Pardiso cannot be handed -- which is
    // also why a border-mode fallback on an all-variables-pinned working set
    // costs no factorization at all.
    EqpResult eliminated_candidate(const QpProblem &qp, const WorkingSet &ws, const Vec &x_k,
                                   detail::KktFactor &kkt, EliminatedFace &face,
                                   QpCounters &counters, detail::InertiaVerdict &verdict,
                                   const QpOptions &opts) const;

    // THE MU-FREE INERTIA RE-READ (R-C').
    // A kWrong verdict at the start repair or the terminal check is re-read on a
    // bound-eliminated factor of the CURRENT working set assembled with
    // dual_mu = 0, in a local KktFactor (the pass's factor and border stack are
    // untouched; each read is one extra factorization). THE RULE: a kOk mu-free
    // read overturns the kWrong. A kSuspect mu-free read overturns it ONLY when
    // a second eliminated read at the pass's own dual_mu reads kOk -- a kSuspect
    // alone (a perturbed zero pivot at mu = 0) cannot tell a PSD-singular face
    // from an indefinite one, so only the border path's K0 verdict is overturned
    // there; the suspect-stall gate then decides a would-be kOptimal as for any
    // kSuspect (correctness guard: AMuFreeSuspectReadDoesNotCertifyASaddle). Any
    // other outcome -- a kWrong mu-free read, a kSuspect with a non-kOk second
    // read, or a BackendError -- leaves the kWrong standing. Known gap
    // (registered): a strict local minimum whose mu-free read is kSuspect and
    // whose dual_mu read is kWrong is not certified (ACOPR57 qp4); the honest fix
    // is the reduced Hessian's inertia on a small face, a later round.
    // independent_working_set only (the option-off walk is unchanged). Returns
    // true iff the verdict was replaced (dep_inertia_rereads counts the calls
    // that read, dep_inertia_reread_flips the replacements).
    // THE ENFORCED TERMINAL CERTIFICATE (stage B; terminal_certificate.h). Reads the certificate
    // on (x, lambda, z) and, on a failure, takes the bounded repairs in this order: (1) a face
    // re-solve WITHOUT regularization (certificate_face_resolve), adopted iff the certificate's
    // first-order conditions hold on it, for any first-order failure while
    // budget.resolves_left > 0; (1b) for a stationarity failure with a column whose rounding
    // floor exceeds the tolerance (TerminalCertificate::floor_ratio > 1), on the incumbent and
    // then on the re-solve's candidate, least-squares multipliers at the same point
    // (detail::certificate_multiplier_fit), adopted iff the first-order conditions hold on them,
    // while budget.multiplier_repairs_left > 0; (2) for a second-order failure, one fresh inertia
    // read of the terminal face per solve (certificate_inertia_reread); (3) a gray row returns to
    // the walk when `gray_return_allowed`; a sign or complementarity failure releases the member it
    // names when budget.releases_left > 0 and `release_allowed`; (4) otherwise kRefuse. On
    // kCertified x/lambda/z are the certified point and z is the re-priced z the certificate read.
    // `trusted`: the deciding inertia verdict was a clean agreeing kOk (or the convex overrule).
    detail::TerminalCertOutcome
    enforce_terminal_certificate(const QpProblem &qp, const WorkingSet &ws, Vec &x, Vec &lambda_e,
                                 Vec &lambda_i, Vec &z, const QpOptions &opts, double cap,
                                 Index cap_eq_rows, bool trusted, bool gray_return_allowed,
                                 bool release_allowed, detail::TerminalCertBudget &budget,
                                 QpCounters &counters) const;
    // The face `ws` re-solved at x with dual_mu = 0 in a LOCAL bound-eliminated factor, then up to
    // kTerminalPolishSteps refinement steps against the UNREGULARIZED face system
    // (polish_eqp_unregularized: primal delta backed out, strict decrease). The factor keeps the
    // primal delta for its regularity on a flat face; the answer is the unregularized system's
    // wherever that system has one. False when no finite answer comes back.
    bool certificate_face_resolve(const QpProblem &qp, const WorkingSet &ws, const Vec &x,
                                  EqpResult &out, QpCounters &counters,
                                  const QpOptions &opts) const;
    // One fresh bound-eliminated factorization of the terminal face at the pass's own
    // regularization; its inertia verdict (a BackendError reads kSuspect).
    detail::InertiaVerdict certificate_inertia_reread(const QpProblem &qp, const WorkingSet &ws,
                                                      const Vec &x, QpCounters &counters,
                                                      const QpOptions &opts) const;

    bool reread_wrong_inertia(const QpProblem &qp, const WorkingSet &ws, const Vec &x_k,
                              QpCounters &counters, const QpOptions &opts,
                              detail::InertiaVerdict &verdict) const;

    // THE CONVEX CERTIFICATE (section 4c). At the certification
    // branch's trusted-kWrong arm, after R-C''s re-read has left the kWrong
    // standing and the post-probe restart has not been taken: a STRUCTURALLY
    // convex H (detail::hessian_is_nonneg_diagonal) at a point whose free block
    // is stationary in opt_tol currency (free_block_is_stationary) replaces the
    // kWrong by kSuspect -- the read is a misread, not evidence -- and counts it
    // (convex_certificates). independent_working_set only. Returns true iff the
    // verdict was replaced. QpOptions::hessian_known_convex stands in for the
    // structural test (a caller's assertion, never verified here).
    static bool convex_overrules_wrong_inertia(const QpProblem &qp, const WorkingSet &ws,
                                               const Vec &x, const Vec &lambda_e,
                                               const Vec &lambda_i, QpCounters &counters,
                                               const QpOptions &opts,
                                               detail::InertiaVerdict &verdict);

    // Border-mode counterpart of eqp_candidate (header contract, step 4):
    // bring K0's border stack in line with `ws`, rebuild K0 if that stack can
    // no longer be trusted, then solve through it. The empty-system
    // short-circuit above has no counterpart here and needs none -- K0 spans
    // all n variables whatever the working set does.
    EqpResult border_candidate(const QpProblem &qp, const WorkingSet &ws, const Vec &x_k,
                               detail::KktFactor &kkt, EliminatedFace &face, BorderState &border,
                               QpCounters &counters, detail::InertiaVerdict &verdict,
                               const QpOptions &opts) const;

    // Shared tail of both entry paths above: decide whether the border stack
    // is usable, spend at most one rebuild trying to make it so, and solve --
    // falling back to the elimination path (and latching where appropriate)
    // when it is not. `opts` is the effective options this solve resolved
    // (see run()'s `eff_opts`).
    EqpResult border_solve_or_fall_back(const QpProblem &qp, const WorkingSet &ws, const Vec &x_k,
                                        detail::KktFactor &kkt, EliminatedFace &face,
                                        BorderState &border, QpCounters &counters,
                                        detail::InertiaVerdict &verdict, bool rebuilt,
                                        const QpOptions &opts) const;

    // The inertia gate for the BORDERED system K0 + live border stack (see
    // the header contract's section 4b for the derivation of both sides).
    // `border.schur` must have a value.
    detail::InertiaVerdict border_inertia_verdict(const QpProblem &qp,
                                                  const BorderState &border) const;

    // Re-run the current iteration's linear algebra for `ws` purely to read
    // the gate off it. Deliberately routed through eqp_candidate rather than
    // a bespoke factorize-and-peek: the verdict must describe the system the
    // LOOP would solve for this working set, including every rebuild, latch
    // and fallback decision. The EqpResult itself is discarded -- in border
    // mode a probe costs a few K0 solves and a dense C rebuild
    // (schur_updates, no factorization); in refactorize mode it costs one
    // factorization, counted like any other.
    //
    // `face` is the LOOP's key, not a throwaway: this call may re-factorize
    // `kkt`, and a key that did not follow it would keep asserting a
    // factorization the probe overwrote (EliminatedFace, fix 2).
    detail::InertiaVerdict probe_inertia(const QpProblem &qp, const WorkingSet &ws, const Vec &x_k,
                                         detail::KktFactor &kkt, EliminatedFace &face,
                                         BorderState &border, QpCounters &counters,
                                         const QpOptions &opts) const;

    // Section 4b's ZERO-MULTIPLIER PROBE, run at the would-be-kOptimal exit.
    // Walks every WEAKLY active working-set member (multiplier numerically
    // zero), most recently added first, tentatively drops each and re-runs the
    // inertia gate on the reduced labeling:
    //   kWrong   the hidden negative curvature is real. The drop is made REAL
    //            (`dropped` filled in exactly as drop_worst fills it) and this
    //            returns true, so the caller RESUMES the loop.
    //   kOk      that constraint hides nothing. Restore it and try the next.
    //   kSuspect treated exactly as kOk -- a fabricated pivot sign is never
    //            ground truth.
    // Returns false if every candidate came back kOk/kSuspect (or there were
    // none), leaving `ws` exactly as it found it. COST WHEN NOTHING IS WEAKLY
    // ACTIVE IS ZERO: an empty candidate list returns before any linear
    // algebra runs.
    // CURVATURE SOURCE: the subproblem Hessian -- the exact model Hessian, or a caller-asserted
    // convex B, in which case this certifies B, not the NLP.
    // `verify` (non-null under qp.converged_refinement): a kWrong is kept
    // only if it returns true for the reduced set -- a VERIFIED direction of negative curvature
    // (the saddle exit's search); otherwise the member is restored as on kOk and counted
    // (probe_unverified_restores).
    bool probe_zero_multiplier_drops(
        const QpProblem &qp, const Vec &x_k, const Vec &shift, const Vec &lambda_i, const Vec &z,
        WorkingSet &ws, detail::KktFactor &kkt, EliminatedFace &face, BorderState &border,
        QpCounters &counters, ProbeState &probe, DropRecord &dropped, const QpOptions &opts,
        const std::function<bool(const WorkingSet &, const DropRecord &)> *verify) const;

    // H's diagonal, gathered once (qp.H stores the upper triangle, so the
    // diagonal entries are the ones with col == row).
    static Vec hessian_diagonal(const QpProblem &qp);

    // Pin variable `i` at a bound, moving x(i) there, per the WHICH BOUND
    // rule in the header contract's section 4b. Returns false (leaving ws and
    // x untouched) if neither bound is finite.
    bool pin_at_best_bound(const QpProblem &qp, WorkingSet &ws, Vec &x, const Vec &grad, Index i,
                           double hii) const;

    // Temporary-vertex start repair (header contract, section 4b). Mutates
    // `ws` and `x` and returns true iff it reached a second-order consistent
    // working set; on failure both are restored to what they were.
    // `opts` is the effective options this solve resolved (see run()'s
    // `eff_opts`), threaded through to probe_inertia -> eqp_candidate; `face`
    // is threaded for the same reason probe_inertia takes it.
    bool repair_temporary_vertex(const QpProblem &qp, WorkingSet &ws, Vec &x,
                                 detail::KktFactor &kkt, EliminatedFace &face, BorderState &border,
                                 QpCounters &counters, const QpOptions &opts) const;

    // Would re-deriving K0 from `ws` reproduce exactly the state we are in?
    // It would iff K0 already spans the current working ROWS (so the rebuild
    // assembles the same matrix) and every live border is a pin (so the
    // re-sync re-adds the same borders). Rebuilding then buys nothing and
    // costs a factorization.
    // The factor this pass holds for exactly `ws` (read-only), or none.
    static detail::DepFactorView dep_factor_view(const WorkingSet &ws, const detail::KktFactor &kkt,
                                                 const EliminatedFace &face,
                                                 const BorderState &border);

    // Does the live border stack represent exactly `ws`'s members?
    static bool border_holds(const WorkingSet &ws, const BorderState &border);

    // The dependency test on one candidate (a row, or a bound of variable
    // `idx`), counted.
    static detail::DepTest test_candidate(const QpProblem &qp, const WorkingSet &ws,
                                          const detail::DepFactorView &view, bool is_ineq,
                                          Index idx, QpCounters &counters, const QpOptions &opts);

    // Detector repair: drops one optional member of `det`'s support. At entry
    // (`seq` null): seed rows, then seed pins, then shifted rows, highest
    // index first. On a re-check: the newest member by `seq` (addition order),
    // highest index on ties. A removed shifted row is marked refused in
    // `refused`. False when the support is mandatory only.
    static bool remove_entry_dependency(WorkingSet &ws, const Vec &shift,
                                        const detail::EntryDetection &det, const ProbeState *seq,
                                        std::vector<std::uint8_t> &refused,
                                        detail::WsMember *removed = nullptr);

    static bool rebuild_would_be_noop(const WorkingSet &ws, const BorderState &border);

    // Assemble + factorize a fresh full-variable K0 for the CURRENT working
    // set and restart the border stack empty. Counted in
    // QpCounters::factorizations. K0's regularized diagonal is built from
    // opts.primal_delta/opts.dual_mu, which is what reuse-key condition (d)
    // tracks.
    //
    // THIS IS THE SOLE SITE that reassigns `border.k0` or factorizes
    // `border.kkt`. It stamps nothing itself: `factorize_checked()` advancing
    // the factor's epoch (and `analyze()` moving its session id at a pattern
    // change) IS the stamp, for EVERY caller.
    //
    // COMMIT-LAST: nothing is published onto `border` until the factorization
    // has SUCCEEDED. Assigning `k0`/`k0_rows` first would publish a NEW K0
    // against the OLD factorization, ledger and Schur cache if the SYMBOLIC
    // analysis then threw -- analyze()'s strong guarantee leaves session
    // id/epoch/inertia untouched, so the usable-numerics reuse conjunct would
    // see a healthy factor and grant reuse, and a second holder would solve
    // against a factor of a matrix that is no longer `border.k0`.
    void rebuild_k0(const QpProblem &qp, const WorkingSet &ws, BorderState &border,
                    QpCounters &counters, const QpOptions &opts) const;

    // Apply the delta between the working set `border`'s ledger currently
    // represents and `ws`, one BorderOps construction per change. Drops run
    // first, in REVERSE ledger order, so the add_border-order indices
    // SchurComplement::drop_border expects stay valid as entries are removed.
    //
    // A pin border's ledger entry names only the VARIABLE, so a bound that
    // switches side needs no border work at all: the pinned value is read from
    // ws.bound_state() when the rhs is built (solve_bordered_eqp), not baked
    // into the border column.
    void sync_borders(const QpProblem &qp, const WorkingSet &ws, BorderState &border,
                      QpCounters &counters, const QpOptions &opts) const;

    static bool has_border(const std::vector<BorderLedgerEntry> &ledger,
                           BorderLedgerEntry::Kind kind, Index target);

    // Scatter the EQP multipliers into full-length vectors and price the
    // bound multipliers from the stationarity residual (eqp_solve.h).
    static void price(const QpProblem &qp, const WorkingSet &ws, const EqpResult &eqp,
                      Vec &lambda_e, Vec &lambda_i, Vec &z);

    // Step 2's drop rule. Returns true (and mutates `ws`) iff something left
    // the working set; false means the point is optimal. `dropped` records
    // WHAT left, which section 4c's ride needs to choose its sign; it is left
    // untouched when nothing is dropped.
    // `pt` (independent_working_set): drop-exempt members are skipped, and the
    // largest violation among them is reported in `exempt_worst`.
    bool drop_worst(const QpProblem &qp, const Vec &shift, const Vec &lambda_i, const Vec &z,
                    WorkingSet &ws, DropRecord &dropped, QpCounters &counters,
                    const WalkSeen *pt = nullptr, double *exempt_worst = nullptr) const;

    // THE EXCHANGE at the ordinary add site, for a blocker the dependency test
    // found dependent (Gill & Wong 2015, Result 3.4(b)). Every sign-constrained
    // member k is oriented c_k^T x <= d_k with m_k >= 0 at optimality, and the
    // test's coefficients give c_r = sum_k v_k c_k + Ae^T v_e. Removable:
    // not an equality, a kFixed pin, or -- on a step that does not move (`moves`
    // false) -- a member that entered at this point. The lock applies ONLY on a
    // zero-motion step: the re-entry rule guards zero-motion cycles, and a
    // moving step changes the point and clears the point memory by
    // construction before the exchange mutates the set. Admissible: removable with
    // v_k ||c_k|| > kDepCoeffTol * max_l |v_l| ||c_l||. j = argmin m_k^+ / v_k
    // (ties: most negative m_k, then largest scaled v_k, then rows before pins,
    // ascending index); sigma = m_j^+ / v_j. New multipliers m - sigma v, and
    // sigma on r. A shifted row is admissible only when no other member is
    // (`j_shifted`, last resort): with v_j > 0 its value on the new face is
    // d_j - g / v_j <= d_j, so the face satisfies it; it is marked
    // shift-refused so the homotopy does not re-admit it. Shifted rows rank
    // LAST: one is never chosen while an unshifted admissible member exists
    // (Debug-asserted in select_exchange).
    //
    // THE LOCKED-VERTEX UNLOCK (R-B). When a
    // zero-motion step finds no admissible member and the rule would END the
    // solve there (no verified certificate, no pass-over within tolerance; on a
    // border-stack pass the border retreat comes first), the scan is repeated
    // (`unlock`) with every member locked ONLY by having entered at this point
    // -- flags kPtEntered without kPtReleased or kPtExempt, i.e. never
    // released here -- made removable, and j is chosen by the min-ratio rule
    // alone with ties to the lowest index (rows before pins, ascending; Bland
    // 1977), shifted rows still last. It can change only a solve that would
    // otherwise end dep_blocker_terminations (dep_unlocks counts it).
    // FINITENESS: the unlocked member is released (kPtReleased), so it can
    // never be unlocked again until the point memory clears (motion, a ride
    // step, or one of the two once-per-solve repairs): each member is unlocked
    // at most once per point, so at most n + mi unlocks per point, and each is
    // also a release event under the zero-motion cap 2(n + mi). No extra cap is
    // needed. Re-entered members (kPtExempt) stay locked: unlocking them too
    // broke ACOPR57 qp0-qp2 (measured).
    struct ExchangePick {
        bool found = false; // an admissible member exists
        bool cond1 = false; // every sign-constrained member's scaled v_k <= tol * max
        bool j_is_ineq = false;
        bool j_shifted = false; // the released member is a shift-driven row
        bool unlocked = false;  // j was admissible only under the unlock (R-B)
        // A shift-driven member row carries a nonzero coefficient (either sign): `g`
        // reads unshifted right-hand sides, so it does not describe the face.
        bool shifted_coeff = false;
        Index j = -1;
        double sigma = 0.0;
        double sign = 1.0; // the blocker's orientation: c_r = sign * (a_r or e_r)
        double g = 0.0;    // sum_k v_k d_k + v_e^T be - d_r
        Vec v_e;           // oriented, per equality row
        Vec v_w;           // oriented, per ws.active_ineq() entry
        Vec v_pin;         // oriented by each pin's side (kFixed as +e_i)
    };
    static ExchangePick select_exchange(const QpProblem &qp, const WorkingSet &ws, const Vec &shift,
                                        const WalkSeen &seen, const detail::DepTest &t,
                                        bool is_ineq, Index idx, BoundState side,
                                        const Vec &lambda_e, const Vec &lambda_i, const Vec &z,
                                        bool moves, bool unlock);

    // THE IMPLIED BLOCKER, asked at the add site before the
    // exchange, on an ORDINARY step only (x_face = x + p, alpha <= 1). The
    // test proves c_r = sum_k v_k c_k + Ae^T v_e + r (verdict kDependent with
    // rho <= kDepTol, so ||r|| = rho ||a_r|| on free columns; structural:
    // r = 0). Every point meeting the members exactly gives c_r^T y = d_r + g
    // + r^T y (g as select_exchange's), and along the exact ordinary step every
    // member moves linearly onto its own constraint, so c_r^T (x + alpha p) =
    // (1 - alpha) c_r^T x + alpha (d_r + g + r^T x_face): the blocker's value
    // is a convex combination of its value at x and at the face. When
    // g + rho ||a_r|| ||x_face,free|| <= feas_tol * row_scale the face meets
    // it, so the EXACT step cannot carry it past max(its violation at x,
    // feas_tol * row_scale) -- it is not a blocker, and its computed rate along
    // p is the step's own leak off the members (A_W p = O(mu lambda)), which at
    // a tied vertex makes every member of a dependent cycle block in turn at
    // zero motion (DALLASM QN QP 6: an exchange keeps the span and so the step,
    // the released member blocks next, and the lock ends the solve). False for
    // a shift-driven blocker or a member row carrying ANY nonzero coefficient
    // while shifted (`g` reads unshifted right-hand sides), an unproved
    // dependency (the integer screen alone, a stalled or un-run test), and on a
    // ride, whose direction is not the step onto the face.
    //
    // THE LEAK BUDGET. The computed step leaks off each member by its
    // regularization footprint (A_W p = mu lambda on the face), so the blocker's leak is
    // bounded by implied_leak_allowance = max(feas_tol * row_scale, sum_k |v_k|
    // max(feas_tol * scale_k, dual_mu |lambda_k|)) over the equality and working inequality
    // rows (pins are exact: 0). An implied blocker is passed over only while its predicted
    // violation at the end of the step, max(0, c^T x - d + alpha c^T p), stays within that
    // allowance -- the pass-over check with the members' absorbency as the allowance, not an
    // exemption (QpCounters::diagnostics.dep_implied_passovers counts the pass-overs that survive).
    // Each member's footprint is min(dual_mu |lambda_k|, kInfeasibilityMarginFactor *
    // kInfeasibilityAbsorbTol * scale_k), floored at feas_tol * scale_k: capped at the exit's
    // structural band, a factor above row_tolerance()'s own cap (which keeps a contradiction
    // from funding its own tolerance; g <= tol has already excluded one here). On the border
    // path the pins' footprints, capped alike, join the sum (their border carries -dual_mu);
    // the eliminated path holds pins exactly. MEASURED: row_tolerance()'s own cap
    // refused DALLASM QN's tenth subproblem -- the QP variable a step, so the equality rows'
    // scale is 1 and the cap 1e-6 -- at predicted violations of 1.01e-6 .. 1.4e-6.
    //
    // A PREFERENCE, NOT A ROUTE. When a step with an implied
    // blocker passed over fails the pass-over check -- its own leak above the budget, or
    // any passed-over blocker's violation at the longer step -- the rule falls
    // back to what the walk would have done without it: the exchange pick of the
    // sequence's first implied blocker with a pick set aside, taken at the step that
    // reached that blocker; else the locked-vertex unlock (R-B); only then the
    // end of the solve. The implied pass-over never makes a new end.
    static bool blocker_implied_by_face(const QpProblem &qp, const WorkingSet &ws, const Vec &shift,
                                        const Vec &x, const Vec &p, const detail::DepTest &t,
                                        const ExchangePick &pick, bool is_ineq, Index idx,
                                        double row_scale, const QpOptions &opts);
    static double implied_leak_allowance(const QpProblem &qp, const WorkingSet &ws,
                                         const ExchangePick &pick, const Vec &x,
                                         const Vec &ai_row_norm1, const Vec &ae_row_norm1,
                                         const Vec &lambda_e, const Vec &lambda_i, const Vec &z,
                                         bool border_path, double row_scale, const QpOptions &opts);

    // The no-admissible-member rule's certificate, VERIFIED, tried whenever no
    // member is admissible (the box-based certificate does not need
    // cond1, and a locked positive-coefficient member leaves cond1 false on an
    // infeasible QP; a cond1 candidate that fails is still kRejected): builds the
    // certificate from the test `t` oriented by `pick.sign` (y_i = min(v, 0) on
    // member rows, the rest in the explicit box part) and true iff its implied
    // bound clears the blocker's limit by more than the structural margin at
    // `row_scale`. The multipliers are first REFINED mu-free on `view`
    // (detail::certificate_coefficients; its solves added to `solves`): t's come
    // from the dual_mu-regularized solve and are O(mu) off, which leaves an
    // O(mu) box_part on free coordinates of an exactly dependent blocker. On a single-row
    // dependency the row's exact coefficient (c's least-squares fit on it over the free columns)
    // replaces the refined one when it lowers the residual: the refinement contracts by ~ mu ||H||
    // / ||a||^2 per step, slowly on a short row. A test with rho == 0 (structural,
    // or no free column) is exact already and is not refined. Box_part entries <= kDepTol * ||c||
    // on coordinates unbounded on the needed side are dropped and their norm kept in
    // QpFarkasCertificate::residual. residual <= exact_tol (kCertExactKappa, the rounding floor):
    // EXACT, the caller ends kInfeasible. Above it: TOLERANCED, a proof only for the QP with the
    // dropped coefficients zeroed, NOT for this one (the dropped term is unbounded on its
    // coordinate): the caller ends kNumericalError at the current iterate (after the border retreat
    // on a border pass) and counts dep_certificate_toleranced. Either is copied into
    // QpSolution::farkas.
    bool verify_farkas(const QpProblem &qp, const WorkingSet &ws, const detail::DepFactorView &view,
                       const detail::DepTest &t, const ExchangePick &pick, bool is_ineq, Index idx,
                       double row_scale, const QpOptions &opts, QpFarkasCertificate &cert,
                       Index &solves) const;

    // THE ROW HALF'S CERTIFICATE, at a terminal point whose rows carry a
    // structural violation. True iff some y (y_e free, y_i >= 0) is VERIFIED to prove this QP
    // (box = qp's, TR included) infeasible beyond its tolerance:
    //   min_{l<=x<=u} w'x - y'b > floor + kInfeasibilityMarginFactor * sum_j |y_j| tol_j,
    // w = Ae'y_e + Ai'y_i, each w_i widened by its rounding bound before the box minimum (a
    // needed infinite bound fails), floor the sum's own rounding (kCertExactKappa), tol_j =
    // row_tolerance(row_scale_j, 0) at worst_structural_violation's row scale. Then every box
    // point violates some row j by more than kInfeasibilityMarginFactor * tol_j. Candidates: the
    // residual at x (no solve), then detail::terminal_null_direction on `view` -- or, when the
    // pass's factor no longer holds for `ws` (a verdict refinement moved it), on a local
    // eliminated factor of `ws` (one factorization, charged as eliminated_candidate charges it);
    // its solves go to dep_test_solves. The local-factor fallback runs a full eliminated EQP
    // solve and charges its eqp_* counters. QpSolution::farkas is left absent (it is
    // blocker-shaped).
    // The row half's VERIFICATION of one candidate (y_e free, y_i clamped >= 0), as stated above
    // verify_terminal_farkas: w widened by its rounding bound before the box minimum, the sum's
    // own rounding floor, the classifier's margin at x's row scales. Also the second reading of
    // an add-site certificate before it may end kInfeasible (THE ROUNDING CHECK).
    // That rounded test is a filter: a y passing it is re-read EXACTLY by the standalone verifier
    // (detail::cert::verify_farkas_exact, integer arithmetic, on this problem's effective box) --
    // min_box w'x - y'b itself must exceed the margin -- because its relative error terms do not
    // cover products that underflow.
    bool farkas_certifies(const QpProblem &qp, const Vec &x, const Vec &ai_row_norm1,
                          const Vec &ae_row_norm1, const QpOptions &opts, const Vec &y_e,
                          const Vec &y_i_raw) const;

    bool verify_terminal_farkas(const QpProblem &qp, const WorkingSet &ws, const Vec &x,
                                const Vec &ai_row_norm1, const Vec &ae_row_norm1,
                                const detail::DepFactorView &view, QpCounters &counters,
                                const QpOptions &opts) const;

    // THE PASS-OVER SCAN: production's ratio scan with the passed-over
    // constraints excluded (the no-admissible rule's pass-over), for ONE
    // pass-over sequence -- p, x and the working set do not change inside it.
    // The candidates (non-working rows with a.p > kEngineDenomTol, free
    // variables moving toward a finite bound, finite ratio) are scored and
    // sorted ONCE, by (ratio, rows before bounds, index): exactly the order in
    // which the full scan's strict `<` keeps the first minimum it meets, so
    // `next` returns the full scan's pick. Each pass-over is then O(1)
    // amortized instead of O(mi + n) -- a measured degenerate vertex
    // of TAX53322 (mi = 32 221) passing over ~4 000-8 000 blockers per minor.
    class PassOverScan {
      public:
        PassOverScan(const QpProblem &qp, const WorkingSet &ws, const Vec &x, const Vec &Aix,
                     const Vec &p);
        // Excludes a constraint from every later `next`.
        void pass(bool is_ineq, Index idx);
        // The smallest unpassed ratio and its constraint, capped at the unit
        // step unless `cap_at_unit` is false (a ride's pass-over: the raw
        // ratio, infinite exactly when nothing blocks).
        double next(const Vec &p, BlockKind &kind, Index &block_idx, BoundState &block_state,
                    bool cap_at_unit);

      private:
        struct Candidate {
            double ratio;
            bool bound;
            Index idx;
        };
        bool passed(const Candidate &c) const {
            return (c.bound ? passed_bound_ : passed_ineq_)[static_cast<std::size_t>(c.idx)] != 0;
        }
        std::vector<Candidate> cands_;
        std::size_t cur_ = 0;
        std::vector<char> passed_ineq_;
        std::vector<char> passed_bound_;
    };

    // Directional derivative of the constraint `dropped` names, along `d`.
    // Stated so that a NEGATIVE value means "d moves into that constraint's
    // feasible side", uniformly for a general row (a_j . x <= b_j) and for a
    // bound pin (x_i <= u_i at an upper bound, -x_i <= -l_i at a lower one).
    double dropped_directional(const QpProblem &qp, const DropRecord &dropped, const Vec &d) const;

    // Does the ride's ray stay inside the current working set -- i.e. does `p`
    // lie in the null space of the working constraints (equalities, working
    // inequality rows, pinned variables)?
    //
    // THIS IS A PRECONDITION OF THE RIDE, not a nicety. The uncapped ratio
    // test SKIPS working rows, on the standing assumption that a step along an
    // EQP direction preserves them -- an assumption the ordinary step earns by
    // being capped at alpha = 1, which lands exactly on the EQP's own point. A
    // ride has no such cap, so any component of p out of that null space sails
    // straight through a working row nothing is watching (the HOMOTOPY, where
    // A_j p != 0 by design, and a DEGENERATE working set, where x sits off the
    // rows by O(dual_mu * |lambda|)). Failing this VETOES the ride (section
    // 4c, THE DECLINED RIDE, says what follows).
    bool ride_stays_in_working_set(const QpProblem &qp, const WorkingSet &ws, const Vec &p) const;

    // Which sign of `p` the ride takes, or 0 to DECLINE the ride entirely.
    //
    // Two conditions, and section 4c requires BOTH:
    //   DESCENT      the objective's directional derivative along the chosen
    //                sign is STRICTLY negative, past a tolerance relative to
    //                ||g_x|| * ||p||. With non-positive curvature this makes
    //                the objective decrease monotonically along the whole ray,
    //                so the working set cannot be revisited at the same
    //                objective.
    //   FEASIBILITY  the chosen sign moves OFF the constraint the drop rule
    //                just released. Its slack is exactly zero, so the other
    //                sign is answered by the ratio test with alpha = 0 and an
    //                immediate re-add -- the cycle this section breaks.
    //
    // At a KKT point of the PRE-drop working set the two provably agree; they
    // CAN disagree on a DEGENERATE working set, where the multipliers split
    // among dependent rows and "lambda_c < 0" stops implying that moving off c
    // improves anything. A disagreement VETOES the ride (section 4c, THE
    // DECLINED RIDE).
    //
    // A FLAT DIRECTION ALSO VETOES, and that is load-bearing: it buys no
    // objective decrease while still pinning a blocker into the working set,
    // which can turn a legitimate small row residual into a spurious
    // kInfeasible at step 5's classifier, and it would contradict 4c's
    // anti-cycling argument, which rests on the decrease being STRICT.
    //
    // With independent_working_set the drop's own PREDICTED slope decides the
    // sign only BELOW the measured slope's resolution (4c, THE FLAT FACE);
    // `predicted` reports that it did.
    int ride_sign(const QpProblem &qp, const DropRecord &dropped, const Vec &p, const Vec &x,
                  bool *predicted = nullptr) const;

    // Whether a drop whose ride ride_sign vetoed is a NOISE drop: its own
    // predicted slope is at or below the resolution of the slope it was meant to
    // predict (4c, THE FLAT FACE). Reads g'p and s from `x` and `p`; no solve.
    bool ride_drop_is_noise(const QpProblem &qp, const DropRecord &dropped, const Vec &p,
                            const Vec &x) const;

    // 2-norm of the dropped constraint's gradient, for ride_sign's tolerance.
    static double dropped_gradient_norm(const QpProblem &qp, const DropRecord &dropped);

    // Section 4c's ride. `p` is the post-drop EQP step, already measured to
    // have non-positive curvature, so the QP is unbounded below along one of
    // +/-p inside the current working set. Steps to the nearest blocker along
    // the admissible sign and puts that blocker into `ws`. `ws` and `x` are
    // left untouched on every outcome but kStepped.
    // CURVATURE SOURCE: the subproblem Hessian -- the exact model Hessian, or a caller-asserted
    // convex B, in which case this certifies B, not the NLP.
    // `dep` (independent_working_set): the pass's factor; a dependent ride
    // blocker is returned in `blocked` (kDependentBlocker), not admitted.
    RideOutcome ride_negative_curvature(const QpProblem &qp, const DropRecord &dropped,
                                        QpCounters &counters, WalkSeen &seen, const Vec &p,
                                        const Vec &Aix, WorkingSet &ws, Vec &x,
                                        const detail::DepFactorView *dep, const QpOptions &opts,
                                        RideBlocker &blocked) const;

    // The ride itself, along a direction already chosen: section 4c's ride after its
    // sign, and THE SADDLE EXIT's. Same outcomes and contract as ride_negative_curvature
    // past its two vetoes.
    RideOutcome ride_direction(QpCounters &counters, WalkSeen &seen, const QpProblem &qp,
                               const Vec &dir, const Vec &Aix, WorkingSet &ws, Vec &x,
                               const detail::DepFactorView *dep, const QpOptions &opts,
                               RideBlocker &blocked) const;

    // THE SADDLE EXIT's direction (section 4c): `ws`'s face factorized at dual_mu = 0 into
    // the caller's `kkt`/`face` (`view` names that factor on return, for the add site),
    // then detail::face_negative_curvature on it. Found nothing there, the search is repeated
    // once on the face shifted by kSaddleShiftFactor * hessian_scale on top of the primal_delta in
    // force (a local factor; `view` still names the unshifted one). Empty when no VERIFIED
    // direction exists (including a failed factorization).
    Vec saddle_direction(const QpProblem &qp, const WorkingSet &ws, const Vec &x,
                         detail::KktFactor &kkt, EliminatedFace &face, QpCounters &counters,
                         const QpOptions &opts, double curvature_tol,
                         detail::DepFactorView &view) const;

    // THE SADDLE EXIT's sign (section 4c), at `x`: the descent sign when g'd resolves; on a
    // flat slope the sign with the larger decrease to its first blocker, a tie preferring the
    // sign that leaves `released` (the previous pass's drop, if any). Empty when the chosen
    // ride would re-enter `released` at zero length (it would undo the drop, not leave the
    // saddle). The same holds for a zero-length re-entry of ANY probe-exempt member or
    // any member the point memory `seen` marks released at this point.
    Vec orient_saddle_direction(const QpProblem &qp, const WorkingSet &ws, const Vec &x,
                                const Vec &Aix, Vec d, const DropRecord *released,
                                const ProbeState &probe, const WalkSeen &seen,
                                double step_tol) const;

    // Step 3. Reports the blocking constraint and the step to it.
    //
    // `cap_at_unit` distinguishes an ordinary EQP step from a ride (section
    // 4c). Set -- every call from the main loop's step path -- alpha is
    // clamped to [0, 1], because 1 lands on the EQP's own solution and a
    // constraint beyond that is not blocking anything (reported kNone). A ride
    // has no such landing point, so it clears the flag and takes the raw
    // ratio; alpha is then finite exactly when a blocker was found.
    //
    // `tied` counts, EXACTLY, how many candidates share the final minimum
    // ratio: resetting on every strict decrease of `best` and incrementing on
    // every exact equality leaves it equal to the true multiplicity, with no
    // second pass and no tolerance. SELECTION IS UNTOUCHED by it.
    //
    static double ratio_test(const QpProblem &qp, const WorkingSet &ws, const Vec &x,
                             const Vec &Aix, const Vec &p, BlockKind &kind, Index &block_idx,
                             BoundState &block_state, bool cap_at_unit, QpCounters &counters);

    // The data perturbation's near-tie set (degeneracy_band.h): the candidates of a ratio test
    // whose minimum `alpha_min` is held by (kind, block_idx) that lie within the bound-band width
    // of it, the minimum's own constraint always included, rows ascending then bounds ascending,
    // appended to `collect`. `Aip` is the ratio test's A_i p; `x_inf` is ||x||_inf. Changes nothing
    // else.
    static void perturb_near_ties(const QpProblem &qp, const WorkingSet &ws, const Vec &x,
                                  const Vec &Aix, const Vec &p, const Vec &Aip, double alpha_min,
                                  double x_inf, const detail::BandState &st, BlockKind kind,
                                  Index block_idx, std::vector<detail::PerturbMember> &collect);

    // const: nothing may mutate opts_ after construction; every field it holds
    // is this engine instance's DEFAULT for that field, resolved against a
    // solve()'s own QpSolveOverrides at the top of run() (`eff_opts`) rather
    // than read directly by most of the engine.
    const QpOptions opts_;
    const QpExperimental experimental_;
    Ledger *ledger_ = nullptr;
    QpDumpConfig dump_;
    mutable QpDumpTag dump_tag_;
    std::string label_prefix_;
    mutable Index solve_counter_ = 0;
    // The thread count in force, and the options fingerprint derived from it and
    // from opts_ at construction. Both are FROZEN for this engine's lifetime --
    // opts_ is, so the hash over it is too, and a changed option means a new
    // engine (SqpSolver::set_options rebuilds). Computed once here rather than
    // per solve because run()'s adoption gate reads it on every call.
    int threads_ = 0;
    hven::linear::DensePolicy dense_policy_ = hven::linear::DensePolicy::kNever;
    std::uint64_t options_hash_ = 0;

    // HOT-START REUSE state (border mode only; see the header contract).
    // border_ persists across solve() calls -- constructed once, in this
    // instance's constructor. The rest track the fingerprint of the problem
    // and the exit working set border_ was last left representing, and whether
    // that snapshot is still trustworthy (border_valid_). Mutable because
    // solve() is logically const even though the engine caches state between
    // calls. Held through a std::shared_ptr so hot_state() can hand a COPY of
    // this pointer to a different QpEngine instance (HotState's OWNERSHIP
    // note) without moving or copying the BorderState. Never null: only ever
    // REASSIGNED, by run()'s ADOPT step.
    mutable std::shared_ptr<BorderState> border_;
    mutable bool border_valid_ = false;
    mutable std::uint64_t border_structural_hash_ = 0;
    mutable std::uint64_t border_values_hash_ = 0;
    // Condition (d): the EFFECTIVE (primal_delta, dual_mu) pair the last
    // trustworthy solve resolved to. Committed alongside the two hashes above
    // on the same clean-kOptimal-exit schedule, and compared against the NEXT
    // solve's own resolved pair before reuse is granted. tr_radius has no
    // counterpart here: it never joins this key at all.
    mutable double border_effective_delta_ = 0.0;
    mutable double border_effective_mu_ = 0.0;
    mutable std::vector<BoundState> border_exit_bound_state_;
    mutable std::vector<Index> border_exit_active_ineq_;
    // Condition (e) (HotState's OWNERSHIP note has the full argument): this
    // engine's own last-trusted (session_id, epoch) pair of whatever object
    // `border_` currently names, compared against that object's LIVE identity
    // at the top of every run() call. That is what detects a DIFFERENT engine
    // having rebuilt the shared object, even when every other fingerprint
    // matches. Joined there by the usable-numerics conjunct.
    mutable std::uint64_t border_kkt_session_id_ = 0;
    mutable std::uint64_t border_kkt_epoch_ = 0;
    // THE RELEASE RE-ADMISSION (Degeneracy): the refinement every EQP solve of the CURRENT run()
    // takes -- kModel at run() entry and exit, kConverged once the walk has re-admitted a released
    // row. Per solve, never carried between solves.
    mutable EqpRefinement eqp_refinement_ = EqpRefinement::kModel;
    const std::atomic<bool> *stop_flag_ = nullptr;
};

} // namespace hven::detail
