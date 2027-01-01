// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

// elastic.h -- the elastic (l1 exact-penalty) tier's subproblem construction.
// The ELASTIC TIER, WARM SEEDING and REPORTED BOUND MULTIPLIER notes cited
// below live in sqp/sqp_solver.h, which includes this file at the point
// the construction stood. Rule of thumb: any "this file"/
// "this header" reference that does not resolve here resolves in
// sqp/sqp_solver.h. The bodies of ElasticQp's two member functions and of
// build_elastic_subproblem / elastic_seed / elastic_project are in
// src/sqp/globalization/soc_elastic_restoration.cpp (with soc.h's and
// restoration.h's). ONE definition stays inline HERE: set_elastic_penalty --
// its own note says why.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <vector>

#include <Eigen/Core>
#include <Eigen/SparseCore>

#include <hven/core/solver_status.h>
#include <hven/core/types.h>
#include <hven/detail/qp/qp_problem.h>
#include <hven/detail/sqp/qp_row_limit.h>

namespace hven::detail {

namespace kernel {
struct KernelStart;
}

// The penalty ladder: rho STARTS at kElasticRhoInit, or -- when infeasibility evidence prices the
// violation higher -- at that norm CAPPED at kElasticRhoMax, and is multiplied by kElasticRhoFactor
// until the relaxation closes or rho reaches it: six escalations from the floor, SEVEN solves.
// With the active-set kernel the multiplier stop (LeastViolationTest) can end it earlier.
//
// WHY A LADDER AT ALL, and why these endpoints. The elastic subproblem is an
// l1 EXACT PENALTY reformulation, and the exact-penalty threshold is the
// subproblem's OWN multiplier norm: for rho > ||lambda*||inf of the unrelaxed
// QP, paying the penalty is strictly worse than satisfying the row, so the
// elastic solution has s == 0 and IS the unrelaxed solution (pinned by a suite
// fixture that straddles the threshold). primal_regularization_initial = 1e2 sits well above the
// multipliers of a well-scaled subproblem; rho_max = 1e8 is where the penalty
// term starts to dominate the double-precision arithmetic of the H block (the
// engine's own regularization pair sits at 1e-8, so 1e8 is the reciprocal scale
// at which the two meet). Neither is a paper constant; they are recorded here
// so a re-derivation has one place to edit.
inline constexpr double kElasticRhoInit = 1e2;
inline constexpr double kElasticRhoMax = 1e8;
inline constexpr double kElasticRhoFactor = 10.0;

/// THE PLACEMENT SAFETY MARGIN: an evidence-placed first rung is additionally capped at
/// `kElasticRhoDualMuSafety / QpOptions::dual_regularization`, SUBJECT TO the `kElasticRhoInit`
/// floor, which outranks it. The walk's `worst_structural_violation` reads a FALSE kInfeasible off
/// a feasible elastic copy once `dual_mu * rho` grows -- measured 6.5e-8 ok at rho 1e6
/// against 6.5e-7 INF at rho 1e7, both at dual_mu 1e-8, so the misfire threshold is ~1e-1 in the
/// product and ~1e-2 is the safe side. At the shipped dual_mu = 1e-8 the cap is 1e6.
///
/// IT IS A MARGIN ON THE FIRST RUNG, not the fix and not a property of the ladder: the rungs
/// above escalate to `kElasticRhoMax` regardless, and at `dual_mu >= 1e-4` the cap sits below
/// the floor, so the floor wins and no achievable placement keeps the product under the margin
/// at all. The measured law above is a BASE-era reading of border mode, where the misfire lived;
/// `ws_algebra == kRefactorize` read this family kOptimal at every cell of the same grid.
///
/// The verdict site covers it (walk_engine.h section 5's VERDICT-SITE FACE REFINEMENT) — in
/// border mode first, and now in BOTH algebras — and the margin remains what it always
/// was: a cheap first-rung placement that keeps the walk away from the residue rather than
/// removing it. Measured with that refinement, border
/// mode: 25 of the 30 `dual_mu` x rho cells of this family CLOSE under the refinement, product 1
/// included; the 5 at `dual_mu >= 1e-4` with rho >= 1e6 read kOptimal on a corner point whose row
/// is off by 15 -- the pre-existing high-rung residue, pinned as such, not covered.
inline constexpr double kElasticRhoDualMuSafety = 1e-2;

/// The stall early-exit tolerance: two consecutive rungs' augmented solutions
/// count as THE SAME rung, not merely close, when they differ by less than this
/// fraction of the previous rung's own scale -- a NUMERICAL-ZERO threshold: at 1e-12
/// relative, what "differs" is rounding, not a rung that changed anything.
inline constexpr double kElasticStallScale = 1e-12;

/// A rung AT kElasticRhoMax counts as "the weight no longer lowers the violation" when the rung
/// below it differs from its violation bound by at most this fraction of max(1, the rung's own
/// bound), in either direction (ElasticLadderReport::weight_exhausted). A tenfold weight increase
/// that moves the bound by under 0.1% of the violation is not trading objective for violation any
/// more.
inline constexpr double kElasticWeightGainRel = 1e-3;

/// THE EVIDENCE TEST of the final rung at kElasticRhoMax (ElasticLadderReport::weight_exhausted),
/// one function so its edges are pinned by a test: the rung has no predecessor to compare with, or
/// the last tenfold increase left the violation bound FLAT -- |gain| <= kElasticWeightGainRel of
/// max(1, the final bound), the gain being prev - final. The test is symmetric on purpose: at the
/// cap the two bounds are the same quantity up to rounding (HS99EXP: gains of 1e-8 on bounds of
/// 1e6, of either sign and of different sign in a Debug and a Release build), so a hard zero
/// threshold would read the rounding of the build, not the ladder. A REAL worsening
/// (gain < -tolerance) is still not exhaustion, nor is a real gain, nor a non-finite bound.
/// It is evidence and no proof; below the cap only LeastViolationTest can say as much, and proves
/// it.
inline bool elastic_weight_gain_exhausted(bool has_prev_rung, double prev_rung_bound,
                                          double rung_bound) {
    // Before both tests: with an infinite bound both sides of the comparison are infinite.
    if (!std::isfinite(rung_bound)) {
        return false;
    }
    if (!has_prev_rung) {
        return true;
    }
    const double gain = prev_rung_bound - rung_bound;
    return std::abs(gain) <= kElasticWeightGainRel * std::max(1.0, rung_bound);
}

/// ElasticQp::eq_slack/ineq_slack entry for a row that was NOT relaxed.
inline constexpr Index kNoSlack = -1;

/// @brief The elastic reformulation of ONE subproblem: the augmented QpProblem
/// plus the bookkeeping needed to read a solution back in the original
/// variables.
///
/// The augmented problem has n + ns variables, the SAME me and mi (slacks add
/// COLUMNS, never rows), and the trust-region window folded into the original
/// block's box -- see build_elastic_subproblem.
struct ElasticQp {
    QpProblem qp; ///< The augmented problem, n_orig + ns variables.
    Index n_orig = 0;
    Index ns = 0; ///< Number of slack columns == number of RELAXED rows.
    /// Per row: the slack's COLUMN INDEX in qp (>= n_orig), or kNoSlack.
    std::vector<Index> eq_slack;   ///< Size me.
    std::vector<Index> ineq_slack; ///< Size mi.
    /// The l1 violation of the RELAXED rows at p_ref — the slack vector of the
    /// feasible-by-construction witness point (p_ref, residuals). The reference
    /// the driver's usability test compares against: an elastic solution whose
    /// slacks sum to this made no progress on the linearized violation at all.
    double violation_l1 = 0.0;
    /// The fall of violation_l1 that an open rung must exceed to be a step:
    /// kElasticUsefulShare * min(1, r) * violation_l1, r the trust radius of
    /// this subproblem (+inf: 1). A ladder that asks for no such fall
    /// (ElasticSeedSource::approach_from) sets -inf. Where the subproblem carries
    /// fewer rows than the model (ElasticSeedSource::all_rows), the fall is read
    /// over all rows of the model and this value is not used.
    double useful_fall = 0.0;
    /// clamp(0, lower, upper) -- the point the residuals were measured at, and
    /// the engine's own solve center for a seed whose x is zeroed. Zero whenever
    /// the iterate is inside its bounds, which every driver-produced iterate is.
    Vec p_ref;
    /// COLUMN SCALE of each slack, sigma_j = max(1, |residual_j|), size ns. The
    /// slack VARIABLE is the row's violation measured in units of sigma_j (see
    /// build_elastic_subproblem for why the variable cannot be the violation
    /// itself).
    Vec slack_scale;

    /// The slack block of an augmented primal vector, in the SCALED variable;
    /// empty when ns == 0. Callers judging feasibility want slack_violations()
    /// instead -- this is the raw variable.
    Vec slacks(const Vec &x_aug) const;

    /// The ACTUAL linearized violation each relaxed row was left with,
    /// sigma_j * s_j -- the quantity in the same units as violation_l1 and
    /// SqpOptions::feas_tol, and therefore the one every test in the driver is
    /// written against.
    Vec slack_violations(const Vec &x_aug) const;

    /// min(1, r_i) of every row (caller_row_units); empty without scaling.
    detail::CallerRowUnits units;

    /// @brief A point's violation with every row read in the caller's units.
    struct CallerViolation {
        double slack_max = 0.0;    ///< the largest slack violation
        double slack_sum = 0.0;    ///< their sum
        double residual_sum = 0.0; ///< what the point misses the relaxed rows by, summed
    };
    /// @brief The point's slack violations and row residuals, each divided by the unit of its
    ///        row; nothing without units.
    std::optional<CallerViolation> caller_violation(const Vec &x_aug) const;

    /// @brief The largest unit of a row that has a slack; 1 without units or slacks.
    double largest_slack_unit() const;
};

/// @brief Builds the elastic reformulation of `qp` at penalty rho.
///
/// WHICH ROWS GET SLACKS: exactly those VIOLATED at p_ref = clamp(0, lower,
/// upper), measured with tolerance `tol`. That choice makes the augmented
/// problem FEASIBLE BY CONSTRUCTION (the witness point (p_ref, residuals)
/// satisfies every relaxed row) and is also minimal: a row satisfied at p_ref
/// is satisfied by the witness, so relaxing it could only add variables the
/// witness never uses.
///
///   INEQUALITY row j (a^T p <= b), violated iff a^T p_ref - b > tol:
///       ONE slack, coefficient -1:   a^T p - s <= b,  s >= 0.
///   EQUALITY row k (a^T p = b), violated iff |b - a^T p_ref| > tol:
///       ONE SIGNED slack, coefficient sigma = sign(b - a^T p_ref):
///                                    a^T p + sigma*s = b,  s >= 0.
///
/// WHY ONE SIGNED SLACK RATHER THAN THE TEXTBOOK s+/s- PAIR. The pair costs two
/// columns per equality and buys violation in EITHER direction; the signed
/// slack costs one and buys violation in the direction the row is ALREADY
/// violated in. Everything this tier needs lives on that side: the witness is
/// feasible so the elastic QP cannot be infeasible; and the relaxed row is a
/// SUPERSET of the original equality containing p_ref, so no step the unrelaxed
/// subproblem could have taken is lost. What IS given up is the freedom to
/// overshoot the target and pay for it -- a real restriction, and the reason
/// the pair remains the named upgrade if a fixture ever shows a step being
/// blocked by it. Nothing in this file's suite does.
///
/// H IS EXTENDED WITH ZEROS -- the slack block is purely LINEAR (penalty
/// entries rho*sigma_j against s >= 0, so the objective term IS
/// rho*||violation||_1): no new nonzeros at all. That trivially satisfies
/// QpProblem::validate's upper-triangle rule, and leaves the augmented Hessian
/// only POSITIVE SEMIdefinite in the slack directions -- safe here for two
/// independent reasons: the engine regularizes the H block (primal_delta, 1e-8
/// by default), and the objective is strictly INCREASING in every slack
/// (coefficient rho*sigma_j > 0) against s >= 0, so no slack direction is a
/// direction of decrease and the zero curvature cannot produce an unbounded ray.
///
/// THE TRUST REGION IS FOLDED INTO THE BOX, not passed as QpSolveOverrides::
/// tr_radius -- a correctness requirement, not style: applying the radius to
/// EVERY variable index would cap every slack at Delta too, and the slack a
/// violated row needs is the size of the VIOLATION, which has nothing to do
/// with the radius; capping it would hand back an infeasible elastic QP,
/// defeating the tier. So the window is computed here (about p_ref, since the
/// seed's primal is zeroed), applied to the ORIGINAL block only, and the solve
/// runs with the +inf sentinel. `tr_radius` may be +inf, in which case the box
/// is the caller's unchanged.
///
/// ON A SCALED SOLVE @p units gives min(1, r_i) of every row and a row is relaxed from
/// min(@p cap, @p tol times its unit) on; without them, from min(@p cap, @p tol). The units are
/// kept in ElasticQp::units. @throws std::invalid_argument if their sizes are not the rows'.
ElasticQp build_elastic_subproblem(const QpProblem &qp, double tr_radius, double rho, double tol,
                                   const CallerRowUnits *units = nullptr,
                                   double cap = std::numeric_limits<double>::infinity());

/// @brief Rewrites the penalty in place -- the SLACK BLOCK OF g AND NOTHING
/// ELSE. The entry is rho * sigma_j, not rho: the slack VARIABLE is the row's
/// violation in units of sigma_j, so this keeps the objective term equal to
/// rho * (the ACTUAL violation), and with it the exact-penalty threshold as a
/// statement about the subproblem's own multipliers at any constraint scale.
///
/// WHAT THIS BUYS, STATED EXACTLY: H/Ae/Ai stay byte-identical across the
/// ladder, so the STRUCTURAL half of walk_engine.h's HOT-START REUSE key
/// survives -- g is not part of that key. Necessary, and NOT sufficient:
/// reuse condition (b) (the seed working set equals the preceding solve's EXIT
/// working set) is a property of how the caller SEEDS the next rung; a caller
/// re-seeding from a stale solution pays a K0 rebuild per rung regardless (which
/// is why the driver chains the seed).
///
/// Deliberately left INLINE (a measurement, not a preference): this function
/// emits NO symbol in a clean Release build and has ZERO direct call sites --
/// full inlining at every use -- and it allocates nothing (one Eigen assignment
/// into an existing block, on the ladder's rung path). Unlike the tier's other
/// builders it does not allocate, so out-of-lining it would turn a measured
/// inline into a call and falsify the premise the rest of the TU carve rests on.
inline void set_elastic_penalty(ElasticQp &e, double rho) {
    e.qp.g.tail(e.ns) = rho * e.slack_scale;
}

/// Where the active-set kernel solves the main subproblems (SqpSolverImpl::kernel_alone), a rung
/// that leaves rows open is worth offering only if it lowers the linearized violation h of the
/// iterate by more than this share of min(1, r) h, r the trust radius (ElasticQp::useful_fall). A
/// share, so that it means the same in every unit of the rows: a full step moves a row in a small
/// unit by less than the feasibility tolerance, and that absolute measure would send feasible
/// problems to restoration.
///
/// The radius, because what a step can gain is bounded by it: without it every step is refused once
/// the radius is small. The least h within radius r is convex in r, so a least rung refused at r <
/// 1 shows that no step of length 1 that keeps the other rows gains more than this share either:
/// the answer does not come from the radius. The 1 is a length in the variables of the subproblem.
///
/// h is the sum over every row of the model, also where the subproblem carries only some of
/// dependent equality rows (ElasticSeedSource::all_rows). THE LIMIT: a least rung of those rows is
/// not least for h, so there the statement above is not proved. A refusal there shows only that the
/// step of the rung does not approach all rows; all that follows from it is that restoration is
/// asked.
///
/// EMPIRICAL, no published constant (the 1e-4 of the funnel paper is a share of the TRUE
/// violation's fall). In measurements with the active-set kernel, 1e-5, 1e-6 and 1e-8 solved the
/// same problems, and 1e-4 and 1e-2 solved fewer. One row far away makes the share small while the
/// others can be met.
inline constexpr double kElasticUsefulShare = 1e-6;

/// The multiplier stop proves a rung's violation v least to within e = max(this fraction of
/// common.feasibility_tol, kElasticLeastRel * v), and never takes away a relaxation that a higher
/// weight could close: what it proves exceeded is at least feasibility_tol, the bound of a closed
/// one. The first term is tied to the tolerance because an absolute e could exceed a violation that
/// a caller with a tight tolerance still wants closed. In such a run, after a rung that lowered h
/// by no more than ElasticQp::useful_fall e is at most that fall: the ladder has then no usable
/// step, and a larger e could hide the one that the next weight finds. The price: the proof covers
/// steps that miss their rows by qp.feasibility_tol, so after such a rung it is out of reach for
/// min(1, r) h below at least about qp.feasibility_tol / kElasticUsefulShare, 1e-3 at the defaults
/// (more for several or large rows), and the ladder runs to its cap.
inline constexpr double kElasticLeastTolFraction = 0.1;
/// The part of e that is relative to v: a smaller one would fall below the rounding of v.
inline constexpr double kElasticLeastRel = 1e-8;

/// What the multiplier stop did in one solve, its restoration phases included. Internal: no public
/// counter, no trace field.
struct ElasticStopCounts {
    Index asked = 0; ///< open rungs that were tested
    Index exact = 0; ///< exact proofs tried (only a candidate that the plain bound passes)
    Index stops = 0; ///< ladders ended by a proof
};

/// @brief THE MULTIPLIER STOP: proves from a rung's multipliers that no higher weight can lower the
///        linearized violation by more than e (kElasticLeastTolFraction).
///
/// It knows nothing of who solved the rung: it reads the elastic QP, a point, row multipliers and
/// the weight.
///
/// THE PROOF. By weak duality any row multipliers y and any w > 0 bound the violation of every step
/// that the elastic QP allows from below (it holds the rows that p = 0 meets, and lets an equality
/// be missed on one side only). "Every such step has a violation above t" is the infeasibility of
/// the elastic rows with one row more, sum_k sigma_k s_k <= t, whose multiplier is w; the exact
/// verifier (detail/qp/kernel/farkas_verifier.h) decides that in integer arithmetic. y needs no
/// accuracy and the rung no optimality: a poor y proves nothing, never something false.
///
/// THE MARGIN. The rung meets its rows and its box to a tolerance, so the statement covers every
/// step that does: outside the box by at most @p row_tol, each row missed by at most @p row_tol
/// times its size max(1, sum |a_ij|). For that the box is moved out by row_tol and the gap must
/// exceed row_tol * sum_i |y_i| size_i. Everything rounded here (the rung's violation, t, the box,
/// the margin) is rounded against the proof.
///
/// A price on a side that is absent (at or beyond infinite_bound) is no proof, however small; it is
/// not dropped. A finite trust region leaves no such side.
class LeastViolationTest {
  public:
    /// @param e       The elastic QP of the ladder; kept by reference. Only its g may change while
    ///                this object lives.
    /// @param row_tol The tolerance to which a rung meets its rows and its box
    ///                (opts.qp.feasibility_tol).
    LeastViolationTest(const ElasticQp &e, double row_tol);

    /// @brief True iff the violation of the rung @p x is proved least to within e.
    ///
    /// Two candidates, neither of which divides: (lambda, rho), and with a previous rung
    /// (lambda - lambda_prev, rho - rho_prev), which removes the part of the multipliers that
    /// belongs to the objective. A bound in plain doubles is formed for each and only refuses.
    /// @param prev_e, prev_i The previous rung's multipliers; read only if @p prev_rho > 0.
    /// @param feasibility_tol common.feasibility_tol
    bool proves_least(const Vec &x, const Vec &lambda_e, const Vec &lambda_i, double rho,
                      const Vec &prev_e, const Vec &prev_i, double prev_rho, double feasibility_tol,
                      ElasticStopCounts &counts);

    /// @brief The rung's violation, sum_k sigma_k s_k plus what it misses its rows by, rounded up;
    ///        nothing if it is not in the box and on its rows to within the margin's tolerance.
    std::optional<double> violation_above(const Vec &x) const;

    /// @brief The gap of the proof that every step has a violation above @p t, in plain doubles.
    ///        -max() where a needed side is absent. Decides nothing in favour of a stop.
    double plain_gap(const Vec &y_e, const Vec &y_i, double w, double t) const;

    /// @brief The proof itself: true iff the exact verifier certifies it.
    bool proves_above(const Vec &y_e, const Vec &y_i, double w, double t);

  private:
    double margin(const Vec &y_e, const Vec &y_i) const;

    const ElasticQp &e_;
    double row_tol_;
    Vec lower_, upper_;   // the box moved out by row_tol_, rounded outward
    Vec size_e_, size_i_; // max(1, sum |a_ij|) per row, rounded up
    Index terms_ = 0;     // an upper bound of the number of terms in any sum here
    SpMatRM rows_;        // the inequality rows and the added row; built at the first proof
};

/// @brief The warm seed for an elastic solve, mapped from the FAILED
/// (kInfeasible) solve of the unrelaxed subproblem: the ORIGINAL variables'
/// bound states carry over index-for-index (same variables, same box up to the
/// folded window), the general rows' activity carries over unchanged (same
/// rows), and the SLACK block starts FRESH -- kFree, at x = 0 -- because no
/// previous solve had any opinion about it. The primal is zeroed exactly as
/// everywhere else in this file: it is the engine's window CENTER, and in step
/// variables that center must be p = 0.
///
/// A size mismatch degrades to "no hint" rather than throwing: the engine
/// ignores a wrongly-sized seed block silently, and the seed is an optimization,
/// never a correctness input.
QpSolution elastic_seed(const ElasticQp &e, const QpSolution &failed);

/// @brief The start of the first rung from the end of the QP that was proved infeasible: its point
/// and its labels, with the slacks at 0. Where the point misses a relaxed row by more than
/// `row_limit`, to the side on which the slack helps, the slack takes up the miss, up to its
/// ceiling, and the place of the row's label in the basis; its column is a multiple of that
/// label's, so the basis stays regular. If the row's label is not basic the slack is superbasic.
/// Every other missed row is left to the kernel. A matter of the path alone, as every start. Empty
/// (kCold) if the sizes do not fit.
kernel::KernelStart widen_start(const ElasticQp &e, const QpProblem &qp,
                                const kernel::KernelStart &failed, double row_limit);

/// @brief THE WITNESS START (`SqpOptions::elastic_witness_start`): moves `seed.x`
/// to the witness (p_ref, |r_j| / sigma_j), which satisfies the bounds and, to the construction's
/// tolerance, the unrelaxed rows of `e.qp`, and frees every seeded bound pin whose bound is not the
/// witness's own coordinate -- the engine moves a pinned x to its bound, which would leave the
/// witness. Seeded rows are kept: a working row is enforced by the step, not at the start. Without
/// it the walk starts at (0, 0), off every relaxed equality row, and spends its minors on phase-1
/// work (YORKNET's elastic QP rose 43 669 -> 53 337 and stopped 1333 off its rows). `qp` is
/// the subproblem `e` was built from. A seed of the wrong size is left unchanged.
void place_elastic_seed_at_witness(const ElasticQp &e, const QpProblem &qp, QpSolution &seed);

/// @brief Reads an augmented solution back in the ORIGINAL variables, so every
/// consumer downstream of the elastic tier (funnel judgment, warm seed, history
/// row, accepted step) sees exactly the shape a plain subproblem would have
/// produced.
///
/// THE STEP is the original block of the augmented primal; slacks are dropped.
///
/// THE RADIUS BITS ARE RE-DERIVED HERE, because the elastic solve was given its
/// window as REAL bounds and so reports tr_active all-false and bound_state
/// kAtLower/kAtUpper at a TR-truncated bound. This function applies the
/// engine's section-6 reporting exclusions itself -- an index pinned at a bound
/// strictly tighter than the CALLER's own bound is TR-pinned, reported kFree
/// with z == 0 and tr_active set -- keeping tr_binding, the radius growth rule,
/// and the warm seed's real-bound-only view identical across both paths.
///
/// carry_multipliers IS FALSE WHENEVER THE RELAXATION STAYED OPEN, and that is
/// not a nicety: at an elastic solution with s_j > 0 the row's own multiplier
/// is FORCED to the penalty (stationarity in s_j reads rho - sigma*lambda_j -
/// z_j = 0 with z_j = 0 when s_j is off its bound, so |lambda_j| = rho), and
/// the contamination spreads to rows that
/// merely SHARE A VARIABLE with a relaxed one (measured on a suite fixture
/// where a row with s == 0 prices at rho as well). Those numbers are penalty
/// parameters wearing the shape of prices; feeding them to eval_hess would
/// build the next Hessian out of rho. They are zeroed instead, exactly as the
/// engine zeroes multipliers on its own kInfeasible/kNumericalError exits and
/// for the identical reason. It is also false for a rung taken for its step
/// although the rule refuses its answer: its stationarity was not verified.
/// When the relaxation CLOSED (every slack at 0) and the rung was accepted, there
/// is no contamination: the elastic solution then satisfies every
/// original row, solves the UNRELAXED subproblem, and its multipliers are that
/// subproblem's.
QpSolution elastic_project(const ElasticQp &e, const QpProblem &qp, const QpSolution &aug,
                           bool carry_multipliers);

} // namespace hven::detail
