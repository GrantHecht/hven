// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// eqp_solve.h — the equality-constrained QP solve over a fixed working set:
// minimizes the QP objective subject to the working inequalities held at
// equality (Ai_row . x = bi_row for rows in ws.active_ineq()) and the
// non-free variables pinned at their bound (qp.lower(i) or qp.upper(i), per
// ws.bound_state()). This is the numerical core every active-set iteration
// calls once its working set is fixed for the step.
//
// --- KKT assembly and rhs ---
//
// assemble_kkt (kkt_assembly.h) builds the regularized, bound-eliminated
// system
//     K = [ H_FF + delta*I   Ae_F^T   Aw_F^T ;
//           Ae_F              -mu*I    0     ;
//           Aw_F              0        -mu*I ]
// with rows [free Hessian | equality | working inequality], sizes
// [n_free | me | n_working], and rhs_shift holding the fixed-variable
// substitution terms in the SAME row layout (see kkt_assembly.h for the
// exact definition). Given the stationarity condition
//     grad(f) + Ae^T lambda_e + Ai^T lambda_i - z = 0    (z == 0 on free vars)
// restricted to the free rows, and the constraint equations Ae x = be,
// Aw x = bw (bw = bi restricted to working rows) restricted to their fixed-
// variable contributions, the solve's right-hand side is
//     rhs = [ -g_F - hess_shift + delta*x_k,F ; be - eq_shift ; bw - ineq_shift ]
// where hess_shift/eq_shift/ineq_shift are rhs_shift's three blocks (in the
// same row order as K). Solving K y = rhs for y = [x_F; lambda_e; lambda_w]
// and scattering x_F back alongside the fixed variables' bound values gives
// the full-space answer.
//
// --- THE PROXIMAL CENTRE `x_k` (M7 W2 E4) ---
//
// The `+ delta*x_k,F` term above is what makes this EQP solve for the STEP
// from the iterate it is called at. The problem solved is
//
//     min  (1/2) x' H x + g' x + (delta/2)||x_F - x_k,F||^2
//     s.t. Ae x = be,  Aw x = bw,  x_P pinned at its bound
//
// whose free-block stationarity row is
//     (H_FF + delta I) x_F + Ae_F' le + Aw_F' lw = -g_F - hess_shift + delta*x_k,F
// and, written in the step p = x - x_k (x_k,P already AT its pins, so
// hess_shift is unchanged by the substitution),
//     (H_FF + delta I) p_F + Ae_F' le + Aw_F' lw = -(g + H x_k)_F - hess_shift.
// The two forms are the same equation; the absolute one is what the code
// assembles, because K is then BIT-IDENTICAL to the unshifted assembly and only
// the free block's rhs moves. `x_k` is the caller's current iterate, and it is
// REQUIRED rather than defaulted: a solve with x_k = 0 is the ABSOLUTE centring
// this engine used before E4, which is a different system, and no call site may
// reach it by omission.
//
// WHY PROXIMAL AND NOT ABSOLUTE. Centred at 0, the regularization minimises
// (delta/2)||x_F||^2 along the face, i.e. it pulls the iterate toward the
// ORIGIN. On a FLAT face (Z'HZ = 0, the restoration LPs and every PSD-singular
// face) that is the only term with any curvature, so the answer is the
// least-norm point of the face and the ORDINARY step ASCENDS f by a positive
// fraction of (delta/2)(||x_F||^2 - ||x+_F||^2): measured on EVERY ordinary
// pass of three exact cycles, with the period's energy ledger closing to 8e-19
// (M7 W2 E3 §1a). Centred at x_k the same term is (delta/2)||p_F||^2, so the
// answer is a DESCENT direction for the face's model by construction and the
// stationarity residual it prices carries -delta*p rather than -delta*x_F --
// zero in the limit, which is what makes the multipliers at a converged point
// exact. Proximal-point regularization of a KKT system in this form is standard:
// Friedlander & Orban 2012 (*A primal-dual regularized interior-point method for
// convex quadratic programs*) and Gill & Wong 2015 (regularized SQP); papers
// only, no source read.
//
// THE PRICE, AND WHERE IT IS PAID. On a flat face the answer is
// p = -(1/delta) P_Z (H x_k + g) (P_Z the projector onto the face's null space),
// so p carries a factor 1/delta and delta*||p|| -- not ||p|| -- is the reduced
// gradient's size. Two of the WALK's tests therefore cannot be written on ||p||
// and are not: its KKT-point test is the free-block stationarity residual and
// its runaway guard is on the iterate and on the ridge scale (walk_engine.h
// section 5). This header's business is the system; that one's is the tests.
//
// --- Sign convention ---
//
// The K/rhs pairing above reproduces exactly the stationarity/constraint
// block the dense oracle solves (tests/qp/support/dense_oracle.h), modulo the
// delta/mu regularization on the diagonal: solving [H C^T; C 0] y = [-g; d]
// yields multipliers that satisfy grad(f) + C^T lambda = 0 DIRECTLY, with no
// sign flip needed. Concretely:
//   - lambda_e is returned with the SAME sign as QpProblem's stationarity
//     multiplier for Ae x = be — no adjustment needed (verified against the
//     oracle's lambda_e in the EqualityOnly-style test).
//   - lambda_w (one entry per row of ws.active_ineq(), in that sorted
//     order) IS lambda_i for those rows directly: lambda_i >= 0 at
//     optimality (qp_problem.h's convention). A negative lambda_w entry
//     signals that row should be DROPPED from the working set.
//   - Bound multipliers z are NOT computed here (EqpResult has no z field).
//     walk_engine.h's price() prices them from the stationarity residual at a
//     non-free variable instead, i.e. z(i) = (Hx + g + Ae^T lambda_e +
//     Ai^T lambda_i)(i) for that i. Per qp_problem.h's convention, z >= 0 is
//     required at an active LOWER bound and z <= 0 at an active UPPER
//     bound; a kFixed variable's z is not sign-constrained.
//
// --- Iterative refinement ---
//
// With mu = 1e-8 (QpOptions default) the regularized solve above differs from
// the exact PROXIMAL equality-QP solution at O(1e-8) in the constraint rows.
// K0 (the system the model actually poses) equals K minus its DUAL
// regularization diagonal, K0 = K - diag(reg) with reg(k) = 0 for Hessian rows
// and -mu for constraint rows, so that residual at y is exactly
//     r = rhs - K0*y = (rhs - K*y) + diag(reg)*y
// computable WITHOUT ever forming K0. Solving K*correction = r against the
// SAME (already-factorized) regularized system and adding the correction to y
// is one step of iterative refinement, bringing accuracy from ~1e-8 to
// ~1e-10..1e-12 — load-bearing for later tolerances.
//
// THE PRIMAL `delta` IS NOT BACKED OUT, and that is the other half of the
// proximal pair (M7 W2 E4, ruling E4-1). Once the regularization is centred at
// x_k it is a TERM OF THE MODEL -- the proximal penalty -- and not an error:
// backing it out targets a system that on a flat face is inconsistent (the
// unregularized face has no minimiser along its null space at all), which is
// measurably worse (E3 §7, mode 1: the refinement step's own residual reaching
// 3.6e+41 there). Keeping it targets the proximal system, whose residual at a
// converged point is -delta*p -> 0, so the fixed point stays exact -- which is
// why the pair improves the terminal KKT residuals by orders of magnitude where
// keeping delta WITHOUT the proximal centring degrades them by four decades
// (E3 §3l, mode 3). The two halves are one change.
//
// --- THE ACCURACY STOP (issue #18) ---
//
// On the independent working set's walk, both paths: when the mandatory model
// step moves some free variable farther than the trust-region radius, the
// answer is refined further, until its last correction is at most
// kAccuracyStopRatio * max(||p_F||inf, step_tol), each further step kept only if
// it shrinks both the residual and the free-variable correction by
// kAccuracyContraction, within kMaxBorderRefineSteps total.
//
// --- THE CONVERGED REFINEMENT (M8 QPC, EqpRefinement::kConverged) ---
//
// The walk arms it for the rest of a solve at its first RELEASE RE-ADMISSION
// (walk_engine.h, Degeneracy), where it replaces the dual_mu rung. Both paths:
// after the mandatory mu-free step, further mu-free steps against the SAME
// proximal target (mu backed out, delta kept) are taken, each kept only if it
// STRICTLY reduces the residual's inf-norm, until that residual is at
// kBorderRefineRelFloor * max(1, ||rhs||inf) or kMaxBorderRefineSteps steps in
// all. It replaces the accuracy stop here and the footprint / STEP RESOLVED /
// accuracy loop on the bordered path; dual_mu = 0 and a dense shifted factor keep
// the model step. No state outlives the solve and no factorization is added.
//
// WHY. Eliminating x from the regularized system gives, per eigen-direction s_i
// of S = A_W (H_FF + delta I)^-1 A_W', lambda_i = s_i lambda*_i / (s_i + mu): each
// mu-free step contracts the multiplier error by mu / (mu + s_i), the same
// contraction a proximal dual centre commit gives (P-1a diagnosis; iterated
// Tikhonov / the proximal method of multipliers, Rockafellar 1976, papers only).
// One step leaves a row s_min ~ mu off its bound by the footprint mu*|lambda|; at
// release that row's allowance collapses to the feasibility floor and the shift
// refresh re-admits it -- the release -> re-admission cycle (PF-1b). Converging
// puts the iterate on the row before it is released. MEASURED (P-1a deciders,
// p1a-diag 51b392194): contraction 0.74 per step on PF1's cycle face. Global
// (every solve) convergence was measured and REJECTED -- it removes the
// zero-centred stabilization a degenerate NLP needs (ALLINITC) -- so it is
// armed only where the walk has evidence the footprint is cycling.
//
// --- THE ROW GUARD's KRYLOV REFINEMENT (walk-rows, EqpRefinement::kRowGuard) ---
//
// The walk's ROW GUARD (walk_engine.h section 5) re-solves a face whose answer landed off its
// rows. Per eigen-direction of S = A_W (H_FF + delta I)^-1 A_W' the regularized factor K is, as a
// preconditioner of the proximal system K0 (mu backed out, delta kept), the identity on the free
// block and s_i / (s_i + mu) on the constraint directions: a cluster at 1 plus one small
// eigenvalue per direction dual_mu does not resolve. The stationary refinement above contracts
// such a direction by mu / (mu + s_i) per step -- 0.99993 on ALLINITC's row -- while GMRES removes
// an isolated eigenvalue in about one iteration. So after the mandatory step, kRowGuard runs
// restarted GMRES (gmres_refine) on K0 d = r, right-preconditioned by K (solve_vec, the factor
// already held: no factorization) and LEFT-SCALED by K's row equilibration, so the residual it
// minimizes weighs the constraint rows against the free rows' O(||H||) entries (without it,
// SPANHYD sqp-qn's 8.6e7 Hessian rows drowned its rows: 30 iterations left them 1.2x their
// tolerance). kRowGuardKrylovCycles cycles of kRowGuardKrylovIters iterations, each cycle kept
// only if the true scaled residual falls. On a face the proximal system does not determine (a
// numerically rank-deficient A_W) nothing converges and the walk's guard keeps the pass's own
// answer. It is the converged refinement's target reached by a Krylov method, not a new model.
// Saad & Schultz 1986 (GMRES; paper only).

// --- THE EQP-SITE RESIDUAL CHECK (M7 W2 E4, ruling E4-4) ---
//
// A regularized solve can also simply be WRONG: on a face with cond(K) ~ 1e11
// whose free block along an O(10)-dimensional null space is delta*I, the
// factor's own answer was measured 2.57e+02 (and, on another cell, 1.34e+14)
// away from solving ITS OWN regularized system, entirely in the constraint rows,
// while a dense re-solve of the same system landed 8e-08 off those rows and
// 3.6e-14 after one refinement step (E3 §1c). That is a LINEAR-SOLVE defect,
// not a model one, and a step toward such an answer is a step toward nothing.
//
// So, before the model's refinement step: r = rhs - K*y is formed (one mat-vec)
// and split; if its CONSTRAINT-ROW part exceeds
// kEqpResidualRefuseTol*(1 + ||rhs_rows||inf) the answer is not accepted. The
// refinement is iterated against that same REGULARIZED system -- the system the
// factor is supposed to solve exactly -- for at most kEqpResidualRefineIters
// solves, each kept only while the row residual strictly falls; and if it still
// fails, the answer is REFUSED (EqpResult::residual_refused) and the caller
// routes the pass to a retreat instead of stepping (walk_engine.h section 5,
// QpCounters::eqp_residual_refusals). A NaN residual REFUSES: every test here is
// written as !(value <= target) for that reason.
//
// ORDER IS LOAD-BEARING: the accuracy loop runs BEFORE the mu-free model step,
// because after that step y no longer solves K y = rhs -- it solves the proximal
// system, whose regularized residual is mu*lambda by construction -- so a check
// placed after it would read the model's own footprint as a defect.
//
// ONE step is all this path takes, and the reason is structural: the shared
// stopping test compares the unregularized residual against the
// regularization footprint ||diag(reg)*y||inf, and after any step the residual
// equals diag(reg) times the LAST CORRECTION — the test reads "the last
// correction is larger than the iterate itself". Here the first solve is a
// genuine regularized solve, so the correction is a small fraction of the
// iterate and the test cannot fire; the cancellation that makes it fire on the
// BORDERED path (bordered_eqp.h's LOAD-BEARING BORDERS note) has no
// counterpart here, which is why that path's loop is unconditional and this
// one has none.

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>
#include <vector>

#include <Eigen/Core>
#include <Eigen/SparseCore>
#include <fmt/format.h>

#include <hven/detail/core/inf_norm.h>
#include <hven/detail/kkt/kkt_assembly.h>
#include <hven/detail/kkt/kkt_factor.h>
#include <hven/detail/qp/qp_problem.h>
#include <hven/detail/qp/working_set.h>
#include <hven/qp/qp_types.h>

namespace hven::detail {

// THE SHARED REFINEMENT BUDGET AND FLOOR. Both EQP paths refine under one
// rule, so both read one pair of constants; they live in the header
// bordered_eqp.h includes (the reverse would be circular).
//
// kMaxBorderRefineSteps is the TOTAL number of refinement steps a solve may
// take INCLUDING the mandatory first one -- not a count of EXTRA steps on top
// of it. Each path's loop can therefore earn at most nine extra steps beyond
// the first, so a system that refuses to converge costs a fixed handful of
// triangular solves rather than an open-ended number.
//
// Ten total suffices with margin for the worst contraction measured (~0.018
// per step, crossing its stopping rule at total step 4 of 10); anything slower
// is barely reducing the residual at all, and the stagnation gate stops the
// loop long before this count does.
constexpr Index kMaxBorderRefineSteps = 10;

// Hard floor beneath the stopping rule, relative to max(1, ||rhs||inf): a
// converged residual flattens out at ~1e-16 of that scale and then oscillates
// in the last bit, so 1e-14 stops the loop rather than spending solves on
// rounding noise. It is a backstop, not the rule -- the
// regularization-footprint test is what normally ends the loop.
constexpr double kBorderRefineRelFloor = 1e-14;

// THE EQP-SITE RESIDUAL CHECK's budget and tolerance (M7 W2 E4, ruling E4-4;
// the header's own section states the check). Shared by both algebras, for the
// same reason the two constants above are: one rule, read in one place.
//
// kEqpResidualRefineIters is a count of EXTRA solves against the REGULARIZED
// system, on top of the one solve every pass already takes. Three, because the
// object being repaired is a linear-solve error on an already-computed
// factorization: refinement against the same factor contracts by a fixed factor
// per step, so a solve the first extra step barely moves will not be rescued by
// a tenth, and the refusal path below is the cheaper answer. The strict-decrease
// safeguard stops the loop earlier than the count does whenever the factor is
// past helping.
constexpr Index kEqpResidualRefineIters = 3;

// Tolerance on an EQP answer's residual against its OWN regularized system, per
// block, as a fraction of (1 + that block's ||rhs||inf) -- floored, per block, by
// the regularization's own footprint on the answer (solve_eqp states that half).
//
// IT IS DELIBERATELY LOOSE, and the reason is that this check is not a feasibility
// or accuracy test -- the classifier owns feasibility, with the footprint
// mu*|lambda| absorbed the way it always was, and the walk has always been robust
// to a mediocre solve -- it is a test of whether the SOLVE HAPPENED AT ALL. The two
// populations it separates were measured, and they are decades apart: answers the
// walk uses successfully sit at 1.1e-13 absolute and at worst 7.8e-03 on a
// 3-variable over-determined face (HS27, where Pardiso perturbs a pivot and the
// answer is still usable), while the failures the check exists for are 2.6e+02,
// 7.1e+02, 9.3e+10 and 1.3e+14 (E3 §1c, §3e). 1e-1 sits between them with more than
// a decade of margin below and three above, and every value in that gap refuses the
// same set on the measured corpus. A tolerance at feas_tol would refuse the usable
// population; one at 1 would let the smallest measured failure through.
constexpr double kEqpResidualRefuseTol = 1e-1;

// THE UNREGULARIZED POLISH's budget at the EQP site (M7 W2 E4 fix round 1,
// ruling E4-11 applied where every answer is produced; polish_eqp_core states
// the loop and its safety argument). Steps against the residual of the face's own
// exact KKT system -- dual mu AND the primal delta backed out -- on the factor the
// solve already paid for, each kept only while that residual strictly falls.
//
// TWO. The proximal answer's bias away from the face's exact KKT point is
// O(primal_delta * ||x* - x_k||) and one step contracts it by another factor of
// order primal_delta / lambda_min(Z'HZ), so on a face with curvature two steps
// take a 1e-08-sized bias past 1e-16; a flat face rejects the FIRST step and
// costs one back-solve. Same number, same reasoning, as
// walk_engine.h's kTerminalPolishSteps, which is the same rule at the terminal
// point.
constexpr Index kEqpPolishSteps = 2;

// THE UNREGULARIZED POLISH's STEP CAP, relative to the answer's own size: a step
// is kept only if it also moves the answer by no more than
// kEqpPolishStepCap * max(1, ||y||inf).
//
// WHY A CAP AND NOT THE STRICT-DECREASE GUARD ALONE. The guard says the step
// solves the face's exact system BETTER; it does not say the step is a POLISH. On
// a nearly dependent face that system is nearly inconsistent, and a step that
// reduces its residual there can be 1/delta-sized -- a DIFFERENT answer, not a
// cleaned one -- and the walk that steps from it is somewhere else entirely.
//
// 1e-6, i.e. TWO DECADES of headroom above the bias this function exists to
// remove: that bias is O(primal_delta * ||x* - x_k||), so O(1e-08) relative at the
// defaults. MEASURED on the 51-dump corpus, both algebras, against NC2 fix1's rows
// as the base:
//
//   cap     base-certified cells lost   recovered / converted
//   none    3 (ACOPR57 qp0, qp4; Cs_STEENBRB qp6)   ACOPP57_def qp0-qp3 on border
//   1e-4    1 (ACOPR57_def/qp4: opt/1736 -> num/2564)   + ACOPR57 qp0, Cs_STEENBRB qp6 back
//   1e-6    0                            + ACOPR57_def/qp4 back, + YORKNET_def/qp0
//
// The mechanism is one and the same read from both ends: the uncapped step that
// repairs `ACOPP57_def`'s bordered face (whose answer is 1.25e-07-stationary
// against the eliminated path's 1.02e-14) is the same kind of step that derails
// `ACOPR57_def`'s, and only the SIZE separates them. A cap tight enough to be the
// bias itself would refuse the legitimate step on a face whose null-space
// curvature is small -- there the bias is delta / lambda_min(Z'HZ) relative, which
// can reach 1e-2 -- and a cap at 1 would not be a cap. At 1e-6 the two cells E4
// converted that this cap gives up are named in the fix-round report; no cell
// certified at the base is lost on either algebra.
constexpr double kEqpPolishStepCap = 1e-6;

// Budget for the VERDICT-SITE face refinement (walk_engine.h's section 5), in
// the same class as kMaxBorderRefineSteps and counted the same way -- TOTAL
// steps kept. It lives beside that constant because it is the same kind of
// bound on the same kind of loop, not because the two loops share a rule:
// this one has no mandatory step (its starting point is a solve the walk has
// already refined once) and it is entered only at a would-be-kInfeasible dead
// end, so every step it takes is one the verdict asked for.
constexpr Index kMaxVerdictRefineSteps = 10;

// THE ACCURACY STOP (header section): the last correction bound, relative to the step.
constexpr double kAccuracyStopRatio = 0.5;
// THE ACCURACY STOP: the per-step contraction a further step must show to be kept.
constexpr double kAccuracyContraction = 0.1;

// THE CONVERGED REFINEMENT (header section): which refinement an EQP solve takes after its
// mandatory mu-free step. kModel is the rule every solve took before M8 QPC. kRowGuard is THE ROW
// GUARD's re-solve (walk_engine.h, section 5; the header section below), on the eliminated path
// only: the bordered path never receives it.
enum class EqpRefinement : unsigned char { kModel, kConverged, kRowGuard };

// THE ROW GUARD's Krylov refinement (header section): iterations per GMRES cycle and cycles. Each
// iteration is one solve through the factor already held and one K0 mat-vec; no factorization.
// Thirty per cycle covers the measured cases (the preconditioned operator is the identity plus
// one eigenvalue s_i / (s_i + mu) per constraint direction the regularized factor does not
// resolve, and GMRES needs about one iteration per such direction); three cycles restart it from
// the improved answer when rounding stalls a cycle (SPANHYD sqp-qn m0 needed two).
constexpr Index kRowGuardKrylovIters = 30;
constexpr Index kRowGuardKrylovCycles = 2;
// THE ROW GUARD's stagnation stop: a cycle whose GMRES residual estimate has not fallen below
// kRowGuardKrylovStallRatio of its start after kRowGuardKrylovStallIters iterations ends there --
// the preconditioned operator then has no small isolated cluster to remove (a numerically
// rank-deficient face, where the mu-free system is not determined), and the iterations left
// would be spent for nothing.
constexpr Index kRowGuardKrylovStallIters = 10;
constexpr double kRowGuardKrylovStallRatio = 0.1;
// THE ROW GUARD's miss budget per QP solve: re-solves that did not land on their rows. After
// this many the guard stands aside for the rest of the solve (the faces it keeps meeting are not
// ones a re-solve determines), so a solve's guard cost is bounded by
// kRowGuardMissBudget * kRowGuardKrylovCycles * kRowGuardKrylovIters solves on misses.
constexpr Index kRowGuardMissBudget = 8;

// THE CONVERGED REFINEMENT's loop, shared by both paths: from `y` with residual `res`, take
// further steps `y += solve(res)` against `residual_of`, each kept only while the inf-norm
// strictly falls (a NaN keeps nothing), until the norm is at `floor` or `max_steps` steps have
// been kept. Returns the steps kept; `y` and `res` are updated in place.
template <class SolveFn, class ResidualFn>
inline Index refine_until_converged(Vec &y, Vec &res, double floor, Index max_steps,
                                    const SolveFn &solve, const ResidualFn &residual_of) {
    double res_inf = detail::nan_sticky_inf_norm(res);
    Index kept = 0;
    while (kept < max_steps && res_inf > floor) {
        const Vec cand = y + solve(res);
        Vec cres = residual_of(cand);
        const double cres_inf = detail::nan_sticky_inf_norm(cres);
        if (!(cres_inf < res_inf)) {
            break; // stagnated, diverging, or NaN -- keep the better answer
        }
        y = cand;
        res = std::move(cres);
        res_inf = cres_inf;
        ++kept;
    }
    return kept;
}

// THE ROW GUARD's Krylov refinement (header section). Restarted GMRES on K0 d = res, the
// PROXIMAL system (dual mu backed out, primal delta kept), right-preconditioned by the regularized
// factor (`solve`) and left-scaled by the diagonal `scale` (the residual is minimized in the norm
// ||diag(scale) r||_2, so the free rows' O(||H||) entries do not drown the constraint rows). At
// most `cycles` cycles of at most `max_iters` iterations; a cycle's correction is KEPT only if the
// true scaled residual of the corrected answer falls (a NaN keeps nothing), and the loop stops at
// the first cycle that keeps nothing or once the scaled residual is at `floor`. Returns the
// iterations spent (one `solve` and one `apply_k0` each); `y` and `res` are updated in place.
template <class SolveFn, class ApplyK0Fn, class ResidualFn>
inline Index gmres_refine(Vec &y, Vec &res, const Vec &scale, double floor, Index max_iters,
                          Index cycles, const SolveFn &solve, const ApplyK0Fn &apply_k0,
                          const ResidualFn &residual_of) {
    Index spent = 0;
    for (Index c = 0; c < cycles; ++c) {
        const Vec r0 = scale.cwiseProduct(res);
        const double beta = r0.norm();
        if (!(beta > floor)) {
            break;
        }
        const Index m = max_iters;
        std::vector<Vec> V;
        std::vector<Vec> Z;
        V.reserve(static_cast<std::size_t>(m) + 1);
        Z.reserve(static_cast<std::size_t>(m));
        Eigen::MatrixXd Hh = Eigen::MatrixXd::Zero(m + 1, m);
        Vec cs = Vec::Zero(m);
        Vec sn = Vec::Zero(m);
        Vec gv = Vec::Zero(m + 1);
        gv(0) = beta;
        V.push_back(r0 / beta);
        Index k = 0;
        for (; k < m; ++k) {
            Z.push_back(solve(V[static_cast<std::size_t>(k)]));
            Vec w = scale.cwiseProduct(apply_k0(Z.back()));
            ++spent;
            // Modified Gram-Schmidt, twice (the second pass keeps the basis orthogonal when
            // the preconditioned operator's small eigenvalues make w nearly dependent).
            for (int pass = 0; pass < 2; ++pass) {
                for (Index i = 0; i <= k; ++i) {
                    const double h = w.dot(V[static_cast<std::size_t>(i)]);
                    Hh(i, k) += h;
                    w -= h * V[static_cast<std::size_t>(i)];
                }
            }
            const double hk1 = w.norm();
            Hh(k + 1, k) = hk1;
            for (Index i = 0; i < k; ++i) {
                const double t = cs(i) * Hh(i, k) + sn(i) * Hh(i + 1, k);
                Hh(i + 1, k) = -sn(i) * Hh(i, k) + cs(i) * Hh(i + 1, k);
                Hh(i, k) = t;
            }
            const double den = std::hypot(Hh(k, k), Hh(k + 1, k));
            if (!(den > 0.0)) {
                break; // a zero (or NaN) column: the cycle ends on the columns before it
            }
            cs(k) = Hh(k, k) / den;
            sn(k) = Hh(k + 1, k) / den;
            Hh(k, k) = den;
            Hh(k + 1, k) = 0.0;
            gv(k + 1) = -sn(k) * gv(k);
            gv(k) = cs(k) * gv(k);
            if (!(std::abs(gv(k + 1)) > floor) || !(hk1 > 0.0)) {
                ++k; // converged, or an invariant subspace: this column is the last
                break;
            }
            if (k + 1 >= kRowGuardKrylovStallIters &&
                !(std::abs(gv(k + 1)) <= kRowGuardKrylovStallRatio * beta)) {
                ++k; // stagnated: the columns so far are used, the cycle ends
                break;
            }
            V.push_back(w / hk1);
        }
        if (k == 0) {
            break;
        }
        const Vec t = Hh.topLeftCorner(k, k).triangularView<Eigen::Upper>().solve(gv.head(k));
        Vec d = Vec::Zero(y.size());
        for (Index i = 0; i < k; ++i) {
            d += t(i) * Z[static_cast<std::size_t>(i)];
        }
        const Vec cand = y + d;
        Vec cres = residual_of(cand);
        if (!(scale.cwiseProduct(cres).norm() < beta)) {
            break; // nothing kept: stagnated, diverging or NaN
        }
        y = cand;
        res = std::move(cres);
    }
    return spent;
}

// The walk's zero-motion scale at the proximal centre x_k.
inline double eqp_step_tol(const Vec &x_k, const QpOptions &opts) {
    return opts.feasibility_tol * std::max(1.0, detail::nan_sticky_inf_norm(x_k));
}

// THE ACCURACY STOP's verdict: last correction `e` against the step `p` (NaN reads unresolved).
inline bool accuracy_resolved(double e, double p, double step_tol) {
    return e <= kAccuracyStopRatio * std::max(p, step_tol);
}

// THE ACCURACY STOP's keep rule for a further step (NaN keeps nothing).
inline bool accuracy_step_contracts(double res_new, double res_old, double corr_new,
                                    double corr_old) {
    return res_new < res_old && res_new <= kAccuracyContraction * res_old &&
           corr_new <= kAccuracyContraction * corr_old;
}

struct EqpResult {
    Vec x, lambda_e, lambda_w;

    /// Refinement steps this ONE solve kept — deliberately two different
    /// meanings by producer, feeding QpCounters' two fields:
    /// solve_eqp reports EXTRA steps beyond the mandatory first (THE ACCURACY
    /// STOP's, summed over its solve rounds; 0 unless it fired), while
    /// solve_bordered_eqp reports TOTAL steps including the mandatory first
    /// (always >= 1).
    Index refine_steps = 0;

    /// THE ROW GUARD's Krylov iterations spent by this solve (kRowGuard only; 0 otherwise):
    /// one solve through the held factor and one K0 mat-vec each.
    Index krylov_iters = 0;

    /// THE EQP-SITE RESIDUAL CHECK's three outputs (M7 W2 E4; see the header's
    /// own section). `row_residual` is ||(rhs - K y)_rows||inf for the answer the
    /// check accepted -- the answer's own miss against the REGULARIZED system it
    /// came out of, in the constraint rows, BEFORE the model's mu-free step;
    /// `residual_refine_iters` the extra solves spent driving it down (a shifted
    /// factor's refine_shifted_solve() solves included; from solve_eqp, summed
    /// over every solve round a platform retake added; 0 on a healthy pass);
    /// `residual_refused` true iff it is still above
    /// kEqpResidualRefuseTol*(1 + ||rhs_rows||inf) -- or NaN -- after the budget,
    /// which means the answer does not solve its own system and the caller must
    /// not step toward it.
    double row_residual = 0.0;
    /// The check's own verdict quantity: the CONSTRAINT-ROW residual measured
    /// against that block's own scale. > 1 is the refusal.
    double residual_ratio = 0.0;
    Index residual_refine_iters = 0;
    bool residual_refused = false;
    /// True iff the answer came from a dense shifted factor and its eta at gate
    /// time (after refine_shifted_solve, before the residual loop, the proximal
    /// step and the polish) missed kDenseShiftedBackwardErrorTol; implies
    /// `residual_refused`. On the border path: the first Schur solve through a
    /// shifted K0, against the unshifted bordered system
    /// (bordered_shifted_backward_error).
    bool shifted_refused = false;

    /// THE UNREGULARIZED POLISH's output (M7 W2 E4 fix1, ruling E4-11): steps
    /// KEPT against the face's own exact KKT system, out of kEqpPolishSteps
    /// offered. 0 means the proximal answer stands -- a flat face, or an answer
    /// already exact -- and is the value on every face whose null space carries no
    /// curvature. Counted into QpCounters::eqp_polish_steps by the callers.
    Index polish_steps = 0;

    /// THE BORDERED ANSWER'S CERTIFICATE failed (bordered_eqp.h,
    /// refine_bordered_solve_iterated; M7 W2 BPS): the refinement ended above its
    /// own target. Set by solve_bordered_eqp on the independent working set's walk
    /// only; the caller takes the eliminated twin for the pass. Always false from
    /// solve_eqp.
    bool border_uncertified = false;

    /// THE PLATFORM-SOLVE RESPONSE (detail/kkt/kkt_factor.h). On the border path:
    /// K0's numerics failed the platform solve check and `platform_retake` is the
    /// retake it calls for; the caller requests it on K0's factor and takes the
    /// eliminated twin for the pass. Always kNone from solve_eqp, which retakes
    /// its own factorization in place and solves again.
    detail::PlatformRetake platform_retake = detail::PlatformRetake::kNone;
    /// The answer came through retake numerics (kScaled or kMatched) and the
    /// residual check above refused it (QpCounters::sparse_retake_refusals).
    bool retake_refused = false;
};

// THE UNREGULARIZED POLISH (M7 W2 E4 fix round 1, ruling E4-11): the loop, and
// then the whole-face entry point below solve_eqp.
// The loop itself, on an assembly and an rhs the caller already holds. `rhs0` is
// the ABSOLUTE unregularized right-hand side -- solve_eqp's rhs WITHOUT its
// proximal `+ delta*x_k,F` term -- and `y` is updated in place. Split out so that
// the rule exists once: solve_eqp calls it on the objects it already has, and
// polish_eqp_unregularized below builds them for a caller that does not.
inline Index polish_eqp_core(const KktAssembly &asm_, const Vec &rhs0, const QpOptions &opts,
                             detail::KktFactor &kkt, Index n_free, Index n_rows, Index max_steps,
                             Vec &y) {
    if (max_steps <= 0 || y.size() == 0) {
        return 0;
    }
    const hven::linear::SolveContextScope solve_context(hven::linear::SolveContext::kPolish);
    // The dual regularization is K's constraint-block diagonal (kkt_assembly.h, THE SCALE-AWARE
    // DUAL REGULARIZATION); the primal delta is added to it here.
    Vec reg = constraint_regularization(asm_.K, n_free);
    reg.head(n_free).setConstant(opts.primal_regularization);
    (void)n_rows;
    const auto residual_of = [&](const Vec &yy) {
        const Vec Kyy = asm_.K.template selfadjointView<Eigen::Upper>() * yy;
        return Vec((rhs0 - Kyy) + reg.cwiseProduct(yy));
    };
    Vec res = residual_of(y);
    double res_inf = detail::nan_sticky_inf_norm(res);
    Index kept = 0;
    for (Index step = 0; step < max_steps; ++step) {
        const Vec delta = detail::solve_vec(kkt, res);
        const double cap =
            detail::kEqpPolishStepCap * std::max(1.0, detail::nan_sticky_inf_norm(y));
        if (!(detail::nan_sticky_inf_norm(delta) <= cap)) {
            break; // not a polish: see kEqpPolishStepCap
        }
        const Vec candidate = y + delta;
        Vec cres = residual_of(candidate);
        const double cres_inf = detail::nan_sticky_inf_norm(cres);
        if (!(cres_inf < res_inf)) {
            break; // stagnated, diverging, or NaN -- keep the better point
        }
        y = candidate;
        res = std::move(cres);
        res_inf = cres_inf;
        ++kept;
    }
    return kept;
}

// Solves the equality-constrained QP defined by `ws`'s working set (working
// inequalities held at equality, fixed/bound variables pinned) via one
// factorize + solve against `kkt`, the EQP-site residual check, then one step of
// iterative refinement against the PROXIMAL KKT residual (see header comment
// above). If `unrefined_out` is non-null, it receives the result BEFORE that
// model step -- intended for tests that need to observe the step's effect in
// isolation, and identical to the raw solve whenever the residual check spends
// nothing.
//
// `x_k` is the PROXIMAL CENTRE: the iterate this EQP is being solved from, of
// size qp.n(). See the header's PROXIMAL CENTRE section -- it is required, and
// passing a zero vector is the pre-E4 ABSOLUTE centring, a different system.
//
// `refinement` selects THE CONVERGED REFINEMENT (header section) in place of the
// accuracy stop; the walk passes it explicitly at every site it owns.
inline EqpResult solve_eqp(const QpProblem &qp, const WorkingSet &ws, const Vec &x_k,
                           detail::KktFactor &kkt, const QpOptions &opts,
                           EqpResult *unrefined_out = nullptr,
                           EqpRefinement refinement = EqpRefinement::kModel,
                           bool factor_held = false) {
    qp.validate();
    if (x_k.size() != qp.n()) {
        throw std::invalid_argument(
            fmt::format("solve_eqp: proximal centre has size {}, expected n = {}",
                        static_cast<long long>(x_k.size()), static_cast<long long>(qp.n())));
    }

    const Index n = qp.n();
    const Index me = qp.me();
    const std::vector<Index> &aw = ws.active_ineq();
    const Index n_working = static_cast<Index>(aw.size());

    KktAssembly asm_ = assemble_kkt(qp, ws, opts);
    const Index n_free = static_cast<Index>(asm_.free_of_full.size());
    const Index dim = n_free + me + n_working;

    // Substitution values for non-free variables -- same rule assemble_kkt
    // uses internally for x_fixed.
    Vec x_fixed = Vec::Zero(n);
    for (Index i = 0; i < n; ++i) {
        switch (ws.bound_state()[static_cast<std::size_t>(i)]) {
        case BoundState::kFree:
            break;
        case BoundState::kAtUpper:
            x_fixed(i) = qp.upper(i);
            break;
        case BoundState::kAtLower:
        case BoundState::kFixed:
            x_fixed(i) = qp.lower(i);
            break;
        }
    }

    // rhs = [-g_F - hess_shift + delta*x_k,F; be - eq_shift; bw - ineq_shift], in
    // the same row order as K (free Hessian rows | equality rows | working-ineq
    // rows). The free block's third term is THE PROXIMAL CENTRE (see the header):
    // it appears on the free rows and nowhere else, because those are the only
    // rows the model's penalty (delta/2)||x_F - x_k,F||^2 differentiates.
    Vec rhs(dim);
    for (Index k = 0; k < n_free; ++k) {
        const Index i = asm_.free_of_full[static_cast<std::size_t>(k)];
        rhs(k) = -qp.g(i) - asm_.rhs_shift(k) + opts.primal_regularization * x_k(i);
    }
    for (Index r = 0; r < me; ++r) {
        rhs(n_free + r) = qp.be(r) - asm_.rhs_shift(n_free + r);
    }
    for (Index k = 0; k < n_working; ++k) {
        const Index row = aw[static_cast<std::size_t>(k)];
        rhs(n_free + me + k) = qp.bi(row) - asm_.rhs_shift(n_free + me + k);
    }

    // A dense factorization the detector flags is refactored shifted;
    // kkt.dense_shifted then gates the one unconditional step below.
    // `factor_held`: the caller guarantees `kkt` already holds THIS K's factorization (THE ROW
    // GUARD re-running the pass's own solve with its Krylov refinement): no factorization, and no
    // platform retake below (a retake is a factorization).
    if (!factor_held) {
        detail::factorize_checked(kkt, asm_.K, detail::DenseShiftSite{n_free});
    }

    auto scatter = [&](const Vec &yy) {
        EqpResult res;
        res.x = x_fixed; // fixed entries already sit at their bound value
        for (Index k = 0; k < n_free; ++k) {
            res.x(asm_.free_of_full[static_cast<std::size_t>(k)]) = yy(k);
        }
        res.lambda_e = yy.segment(n_free, me);
        res.lambda_w = yy.segment(n_free + me, n_working);
        return res;
    };

    // ---- THE EQP-SITE RESIDUAL CHECK (E4-4; see the header's own section) ----
    // The answer's miss against the system it was just solved FROM, over the
    // CONSTRAINT ROWS, against that block's own scale, as a single ratio: > 1 is a
    // refusal. Every test is written as !(v <= t) so a NaN refuses.
    const Index nc = me + n_working;
    const auto regularized_residual = [&](const Vec &yy) {
        const Vec Kyy = asm_.K.template selfadjointView<Eigen::Upper>() * yy;
        return Vec(rhs - Kyy);
    };
    const double rhs_rows_inf = nc > 0 ? detail::nan_sticky_inf_norm(rhs.segment(n_free, nc)) : 0.0;
    // THE SCALES CARRY THE REGULARIZATION'S OWN FOOTPRINT ON THIS ANSWER --
    // delta*||x_F|| on the free block, mu*||lambda|| on the rows. Those are the
    // sizes of terms that are IN the regularized equations, so a residual at or
    // beneath one of them is inside the regularization the engine already absorbs
    // everywhere else (walk_engine.h's row_tolerance, violation_is_structural), not
    // evidence that the factor failed. Without them the check refuses answers the
    // walk has always used: measured, HS10 and HS27 leave a row residual of
    // 3.1e-05 and 7.8e-03 on 3-variable faces whose multipliers are the 1/mu-sized
    // artifacts an over-determined working set legitimately produces, and refusing
    // those turns two kOptimal exits into kNumericalError.
    // THE CONSTRAINT ROWS ONLY (E4-4's own wording), and that is a MEASURED
    // choice, not a reading of convenience: the same check applied to the FREE
    // block as well refuses the first solve of every restoration cell in the
    // corpus -- `Cs_STEENBRB` qp1 at 1.95x its free-block scale, `A0_YORKNET` qp3
    // at 1.01x -- on faces whose row residual is 1.3e-08 and 6.8e-07 and which the
    // walk then solves to the Clarabel optimum. A flat face's free block IS
    // delta*I, so its stationarity rows are the ill-conditioned half by
    // construction and their residual is not evidence about the solve. The
    // non-finite answers the free block would have caught are caught where they
    // belong, on the answer itself (walk_engine.h section 5).
    const auto ratio_of = [&](const Vec &yy, const Vec &r) {
        if (nc == 0) {
            return 0.0;
        }
        const double scale = std::max(detail::kEqpResidualRefuseTol * (1.0 + rhs_rows_inf),
                                      opts.dual_regularization *
                                          detail::nan_sticky_inf_norm(yy.segment(n_free, nc)));
        return detail::nan_sticky_inf_norm(r.segment(n_free, nc)) / scale;
    };

    // One step of iterative refinement against the PROXIMAL system, whose only
    // regularization is the DUAL one: r = rhs - K0*y = (rhs - K*y) + diag(reg)*y,
    // solved with the same (already-factorized) regularized system. The primal
    // delta stays in the target because it is a term of the model -- see the
    // header's Iterative refinement section.
    // The dual regularization is K's constraint-block diagonal, row by row (kkt_assembly.h, THE
    // SCALE-AWARE DUAL REGULARIZATION).
    const Vec reg = constraint_regularization(asm_.K, n_free);

    const auto residual_of = [&](const Vec &yy) {
        const Vec Kyy = asm_.K.template selfadjointView<Eigen::Upper>() * yy;
        return Vec((rhs - Kyy) + reg.cwiseProduct(yy));
    };

    // THE SOLVE ROUNDS. One round on the factorization above, and one more each
    // time THE PLATFORM SOLVE CHECK (detail/kkt/kkt_factor.h) retakes it IN
    // PLACE: the answer the engine has refined against K -- the residual loop's,
    // or at dual_mu = 0 (where the proximal system IS K) the proximal step's --
    // is judged with the residual check's verdict for the escalation, and a
    // failure retakes the factorization of this same K (no re-assembly, no
    // platform refactorization) and solves again. Bounded: a retake that fails
    // disarms the check, and kMatched numerics are never judged, so there are
    // at most three rounds. Every round's residual-check solves are SPENT and
    // counted (residual_refine_iters); the last round's answer is the one
    // returned.
    // THE ACCURACY STOP (header section), from the answer before the model step
    // (`before`) to the answer after it (`yy`, refined in place). Returns the steps kept.
    const auto free_inf_of = [&](const Vec &v) {
        return n_free > 0 ? detail::nan_sticky_inf_norm(Vec(v.head(n_free))) : 0.0;
    };
    const auto refine_to_accuracy = [&](const Vec &before, Vec &yy) -> Index {
        bool exceeds_radius = false;
        for (Index k = 0; k < n_free; ++k) {
            exceeds_radius =
                exceeds_radius || std::abs(yy(k) - before(k)) > opts.trust_region_radius;
        }
        if (!exceeds_radius) {
            return 0;
        }
        const auto free_step = [&](const Vec &v) {
            double m = 0.0;
            for (Index k = 0; k < n_free; ++k) {
                m = detail::nan_sticky_max(
                    m, std::abs(v(k) - x_k(asm_.free_of_full[static_cast<std::size_t>(k)])));
            }
            return m;
        };
        const double step_tol = eqp_step_tol(x_k, opts);
        double last = free_inf_of(Vec(yy - before));
        Vec res = residual_of(yy);
        double res_inf = detail::nan_sticky_inf_norm(res);
        Index kept = 0;
        for (Index step = 1; step < detail::kMaxBorderRefineSteps; ++step) {
            if (accuracy_resolved(last, free_step(yy), step_tol)) {
                break;
            }
            const Vec corr = detail::solve_vec(kkt, res);
            const Vec cand = yy + corr;
            Vec cres = residual_of(cand);
            const double cres_inf = detail::nan_sticky_inf_norm(cres);
            const double corr_inf = free_inf_of(corr);
            if (!accuracy_step_contracts(cres_inf, res_inf, corr_inf, last)) {
                break;
            }
            yy = cand;
            res = std::move(cres);
            res_inf = cres_inf;
            last = corr_inf;
            ++kept;
        }
        return kept;
    };
    Index accuracy_steps = 0;
    Index krylov_iters = 0;

    Vec y;
    Vec r_reg;
    bool shifted_refused = false;
    double ratio = 0.0;
    bool refused = false;
    double row_residual = 0.0;
    Index res_spent_rounds = 0;
    for (;;) {
        y = detail::solve_vec(kkt, rhs);
        const Index shift_iters = detail::refine_shifted_solve(asm_.K, rhs, kkt, y);
        // A shifted factor's answer is used only if it solves K itself (kkt_factor.h).
        shifted_refused = detail::shifted_solve_refused(asm_.K, rhs, kkt, y);

        r_reg = regularized_residual(y);
        ratio = ratio_of(y, r_reg);
        Index res_iters = 0;
        Index res_spent = shift_iters;
        while (!(ratio <= 1.0) && res_iters < detail::kEqpResidualRefineIters) {
            // COUNTED BEFORE THE SAFEGUARD: the solve below is spent whether or not
            // its candidate is kept (solver_counters.h's eqp_refine_iters).
            ++res_iters;
            ++res_spent;
            const Vec candidate = y + detail::solve_vec(kkt, r_reg);
            Vec candidate_r = regularized_residual(candidate);
            const double candidate_ratio = ratio_of(candidate, candidate_r);
            if (!(candidate_ratio < ratio)) {
                break; // stagnated, diverging, or NaN -- keep the better answer
            }
            y = candidate;
            r_reg = std::move(candidate_r);
            ratio = candidate_ratio;
        }
        res_spent_rounds += res_spent;
        refused = !(ratio <= 1.0) || shifted_refused;
        row_residual = nc > 0 ? detail::nan_sticky_inf_norm(r_reg.segment(n_free, nc)) : 0.0;
        // The answer refined against K, for the platform solve check below (copied
        // only where the check applies).
        const bool platform_check = !factor_held && detail::platform_solve_check_applies(kkt);
        const Vec y_refined = platform_check ? y : Vec();

        if (unrefined_out != nullptr) {
            *unrefined_out = scatter(y);
        }

        if (!kkt.dense_shifted) {
            const Vec y_model = y;
            y = y + detail::solve_vec(kkt, residual_of(y));
            if (refinement == EqpRefinement::kConverged && opts.dual_regularization > 0.0) {
                // THE CONVERGED REFINEMENT (header section), in place of the accuracy stop.
                Vec res = residual_of(y);
                accuracy_steps += refine_until_converged(
                    y, res,
                    detail::kBorderRefineRelFloor * std::max(1.0, detail::nan_sticky_inf_norm(rhs)),
                    detail::kMaxBorderRefineSteps - 1,
                    [&](const Vec &r) { return detail::solve_vec(kkt, r); }, residual_of);
            } else if (refinement == EqpRefinement::kRowGuard && opts.dual_regularization > 0.0) {
                // THE ROW GUARD's Krylov refinement (header section), in place of the accuracy
                // stop. The scale is K's row equilibration (1 / the largest |entry| of each row of
                // the symmetric K, floored at 1), computed once here.
                Vec scale = Vec::Ones(dim);
                for (Index k = 0; k < asm_.K.outerSize(); ++k) {
                    for (SpMatRM::InnerIterator it(asm_.K, k); it; ++it) {
                        const double a = std::abs(it.value());
                        scale(it.row()) = std::max(scale(it.row()), a);
                        scale(it.col()) = std::max(scale(it.col()), a);
                    }
                }
                scale = scale.cwiseInverse();
                const auto apply_k0 = [&](const Vec &v) {
                    return Vec(Vec(asm_.K.template selfadjointView<Eigen::Upper>() * v) -
                               reg.cwiseProduct(v));
                };
                Vec res = residual_of(y);
                krylov_iters += gmres_refine(
                    y, res, scale,
                    detail::kBorderRefineRelFloor * std::max(1.0, scale.cwiseProduct(rhs).norm()),
                    detail::kRowGuardKrylovIters, detail::kRowGuardKrylovCycles,
                    [&](const Vec &r) { return detail::solve_vec(kkt, r); }, apply_k0, residual_of);
            } else if (opts.independent_working_set) {
                accuracy_steps += refine_to_accuracy(y_model, y);
            }
        } else {
            // A shifted factor answers a different system: the step is kept only
            // if it reduces the proximal residual (a NaN keeps nothing).
            const Vec candidate = y + detail::solve_vec(kkt, residual_of(y));
            if (detail::nan_sticky_inf_norm(residual_of(candidate)) <
                detail::nan_sticky_inf_norm(residual_of(y))) {
                y = candidate;
            }
        }

        if (!platform_check) {
            break;
        }
        const detail::PlatformRetake retake = detail::platform_solve_response(
            kkt, asm_.K, rhs, opts.dual_regularization == 0.0 ? y : y_refined, refused);
        if (!detail::retake_in_place(kkt, asm_.K, retake)) {
            break;
        }
    }

    // ---- THE UNREGULARIZED POLISH (E4-11; polish_eqp_core, and the header's own
    // section) ----
    // The step above targets the PROXIMAL system, whose answer is the face's exact
    // KKT point only in the limit x_k -> x*; away from it the answer carries an
    // O(delta*||x* - x_k||) bias, which is a real error in the answer even though
    // delta is a real term of the model. So the face's OWN exact system is targeted
    // next, for at most kEqpPolishSteps steps, each kept ONLY while that residual
    // strictly falls -- and on a flat face, where that system has no answer along
    // the null space at all, the first step is rejected and the proximal answer is
    // what this function returns. The guard is the whole safety argument and it is
    // structural, not tuned: see polish_eqp_core.
    Vec rhs0 = rhs;
    for (Index k = 0; k < n_free; ++k) {
        rhs0(k) -= opts.primal_regularization * x_k(asm_.free_of_full[static_cast<std::size_t>(k)]);
    }
    const Index polish_kept =
        polish_eqp_core(asm_, rhs0, opts, kkt, n_free, nc, detail::kEqpPolishSteps, y);

    EqpResult out = scatter(y);
    out.polish_steps = polish_kept;
    out.refine_steps = accuracy_steps;
    out.krylov_iters = krylov_iters;
    out.row_residual = row_residual;
    out.residual_ratio = ratio;
    out.residual_refine_iters = res_spent_rounds;
    out.residual_refused = refused;
    out.shifted_refused = shifted_refused;
    out.retake_refused = refused && kkt.numerics != detail::PlatformRetake::kNone;
    return out;
}

// THE UNREGULARIZED POLISH (M7 W2 E4 fix round 1, ruling E4-11).
//
// Iterative refinement of an EQP answer `io` on the face `ws`, against the
// residual of the system with BOTH regularizations backed out -- the dual mu AND
// the primal delta, i.e. the face's OWN exact KKT system
//
//     H_FF x_F + Ae_F' le + Aw_F' lw = -g_F - hess_shift
//     Ae x = be,   Aw x = bw
//
// taken on the ALREADY-FACTORIZED `kkt` (no factorization, one assembly and two
// mat-vecs per step), at most `max_steps` steps, each KEPT only while the
// infinity norm of that residual STRICTLY FALLS. Returns the number of steps
// kept and rewrites `io.x`, `io.lambda_e` and `io.lambda_w` only if that number
// is nonzero; nothing else on `io` is touched. A NaN residual keeps nothing
// (every test is written as !(v < w)).
//
// WHY THE STRICT-DECREASE GUARD IS THE WHOLE SAFETY ARGUMENT, and why this
// function is therefore safe to call on ANY face. The proximal system this
// engine solves is the one the model poses (eqp_solve.h's Iterative refinement
// section: delta is a TERM, not an error), and its answer carries an
// O(delta * ||x* - x_k||) bias away from the face's exact KKT point. On a face
// with curvature along its null space the unregularized system above HAS that
// point, the refinement converges to it, and one or two steps remove the bias --
// which is what a terminal point, and an exact face re-solve, are asked for. On
// a FLAT face (Z'HZ = 0) it has NO solution along the null space at all; the
// step is then 1/delta-sized and does not reduce the null-space component of the
// residual by construction, so the guard rejects it and the proximal answer
// stands untouched. That is the same rule, and the same reason, as the refinement
// safeguard in QpEngine::refine_terminal_mu_free (E2 fix4), which this function
// is factored out of; it is deliberately NOT a curvature test, because a
// residual that falls IS the evidence and a curvature estimate would be a proxy
// for it.
//
// `opts` must be the options the ANSWER was produced under: both regularizations
// are read off it to form K0 = K - diag(reg), reg = [+primal_delta on the free
// rows; -dual_mu on the constraint rows], so the residual is computable without
// ever forming K0. A caller that has already zeroed one of the two (the mu-free
// re-solve) passes its own options and this function backs out what is left.
inline Index polish_eqp_unregularized(const QpProblem &qp, const WorkingSet &ws,
                                      detail::KktFactor &kkt, const QpOptions &opts,
                                      Index max_steps, EqpResult &io) {
    if (max_steps <= 0) {
        return 0;
    }
    const Index me = qp.me();
    const std::vector<Index> &aw = ws.active_ineq();
    const Index n_working = static_cast<Index>(aw.size());
    const KktAssembly asm_ = assemble_kkt(qp, ws, opts);
    const Index n_free = static_cast<Index>(asm_.free_of_full.size());
    const Index dim = n_free + me + n_working;
    if (dim == 0) {
        return 0;
    }

    // The ABSOLUTE unregularized rhs: solve_eqp's own rhs WITHOUT its proximal
    // `+ delta*x_k,F` term, which belongs to the penalty this function removes.
    Vec rhs(dim);
    for (Index k = 0; k < n_free; ++k) {
        rhs(k) = -qp.g(asm_.free_of_full[static_cast<std::size_t>(k)]) - asm_.rhs_shift(k);
    }
    for (Index r = 0; r < me; ++r) {
        rhs(n_free + r) = qp.be(r) - asm_.rhs_shift(n_free + r);
    }
    for (Index k = 0; k < n_working; ++k) {
        rhs(n_free + me + k) =
            qp.bi(aw[static_cast<std::size_t>(k)]) - asm_.rhs_shift(n_free + me + k);
    }

    Vec y(dim);
    for (Index k = 0; k < n_free; ++k) {
        y(k) = io.x(asm_.free_of_full[static_cast<std::size_t>(k)]);
    }
    y.segment(n_free, me) = io.lambda_e;
    y.segment(n_free + me, n_working) = io.lambda_w;

    const Index kept = polish_eqp_core(asm_, rhs, opts, kkt, n_free, me + n_working, max_steps, y);
    if (kept == 0) {
        return 0;
    }
    for (Index k = 0; k < n_free; ++k) {
        io.x(asm_.free_of_full[static_cast<std::size_t>(k)]) = y(k);
    }
    io.lambda_e = y.segment(n_free, me);
    io.lambda_w = y.segment(n_free + me, n_working);
    return kept;
}

} // namespace hven::detail
