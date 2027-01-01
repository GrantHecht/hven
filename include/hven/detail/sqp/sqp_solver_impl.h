// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief The solver behind SqpSolver: the class SqpSolverImpl, and the functions, constants and
///        records that its files share. The README.md in src/sqp/driver/ says which file holds
///        which step of the method.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

#include <Eigen/SparseCore>
#include <fmt/format.h>

#include <hven/core/ledger.h>
#include <hven/detail/model/absent_bound.h>
#include <hven/detail/model/nlp_model.h>
#include <hven/detail/model/nlp_model_assembly.h>
#include <hven/detail/model/problem_scaling.h>
#include <hven/detail/qp/ipqp/ipqp_engine.h>
#include <hven/detail/qp/qp_problem.h>
#include <hven/detail/qp/qp_solve_overrides.h>
#include <hven/detail/qp/ssn/ssn_engine.h>
#include <hven/detail/qp/walk/walk_engine.h>
#include <hven/detail/qp/working_set.h>
#include <hven/detail/solver/declared_diagnostics.h>
#include <hven/detail/solver/experimental_resolved.h>
#include <hven/detail/solver/result_access.h>
#include <hven/detail/solver/solve_in_flight.h>
#include <hven/detail/sqp/asked_subproblems.h>
#include <hven/detail/sqp/assembly_eval_seam.h>
#include <hven/detail/sqp/globalization/elastic.h>
#include <hven/detail/sqp/globalization/funnel.h>
#include <hven/detail/sqp/globalization/linearized_infeasibility.h>
#include <hven/detail/sqp/globalization/relative_end_test.h>
#include <hven/detail/sqp/globalization/restoration.h>
#include <hven/detail/sqp/globalization/soc.h>
#include <hven/detail/sqp/globalization/trust_region.h>
#include <hven/detail/sqp/inner_boundary.h>
#include <hven/detail/sqp/kernel_qp_adapter.h>
#include <hven/detail/sqp/nlp_eval.h>
#include <hven/detail/sqp/qp_inexact_acceptance.h>
#include <hven/detail/sqp/quasi_newton/qn_lift_bridge.h>
#include <hven/detail/sqp/quasi_newton/qn_models.h>
#include <hven/detail/sqp/sqp_major_row.h>
#include <hven/detail/warmstart/crossover.h>
#include <hven/linear/dense_policy.h>
#include <hven/qp/qp_types.h>
#include <hven/sqp/sqp_solver.h>
#include <hven/sqp/sqp_solver_types.h>
#include <hven/trace/trace.h>
#include <hven/warmstart/ipm_polish_extension.h>
#include <hven/warmstart/seeding.h>
#include <hven/warmstart/sqp_warm_start.h>
#include <hven/warmstart/warm_start.h>

namespace hven {
class ConsoleTraceSink;
class FanOutTraceSink;
} // namespace hven

namespace hven::detail {

class FeasiblePointJudge;

class EqualityBasis;
struct SecondOrderCheckResult;

/// @brief Evaluates f, the constraints and their first derivatives at @p x. A block without rows is
///        not asked for. `all_finite` of the result says nothing of the Jacobians.
/// @throws std::invalid_argument if @p x or something the model returns has a wrong size.
NlpEval eval_nlp(const NlpModel &model, const Vec &x);

/// @brief Evaluates f, cE and cI at @p x. The derivatives of the result are zeros of the right
///        size, not values, and `all_finite` speaks of f, cE and cI.
/// @throws std::invalid_argument if @p x, cE or cI has a wrong size.
NlpEval eval_nlp_values(const NlpModel &model, const Vec &x);

/// @brief Adds the derivatives at @p x to a result of eval_nlp_values() at the same point.
/// @throws std::invalid_argument if a derivative has a wrong size.
void upgrade_to_full(const NlpModel &model, const Vec &x, NlpEval &ev);

/// @brief The violation h: the sum of |cE| and of the positive parts of cI, without the bounds. A
///        NaN row makes it NaN.
double constraint_violation_l1(const NlpEval &ev);

/// @brief The same sum for the rows linearized at the point of @p ev, at the step @p p, over every
///        row of the model. With @p sc it is read in the caller's units.
/// @return Null where @p p has a wrong size or is not finite.
std::optional<double> linearized_violation_all_rows(const NlpEval &ev, const Vec &p,
                                                    const ProblemScaling &sc = {});

/// @brief The sum of what @p x misses the bounds by; NaN if @p x has a NaN.
/// @throws std::invalid_argument if the sizes differ.
double box_violation_l1(const Vec &x, const Vec &lo, const Vec &up);

/// @brief What a point may miss and still be called optimal.
struct OptimalityLimits {
    /// @brief For stationarity; the convergence test also takes it for the sign of a row's
    ///        multiplier.
    double stationarity = 0.0;
    /// @brief For a multiplier times its slack or distance.
    double complementarity = 0.0;

    OptimalityLimits(double both = 0.0) noexcept : stationarity(both), complementarity(both) {}
};

/// @brief The largest limits that the relative test (sqp.relative_optimality_test) can reach,
///        however large the multipliers are. IPOPT holds its scaled test to the same two numbers
///        (dual_inf_tol, compl_inf_tol).
inline constexpr double kRelativeStationarityCeiling = 1.0;
inline constexpr double kRelativeComplementarityCeiling = 1e-4;

/// @brief The limits of the relative test: @p tol times max(1, @p largest_price), cut to the two
///        above and never below @p tol. @p tol itself where @p largest_price is not finite.
inline OptimalityLimits relative_optimality_limits(double tol, double largest_price) noexcept {
    OptimalityLimits limits(tol);
    if (std::isfinite(largest_price)) {
        const double scaled = tol * std::max(1.0, largest_price);
        limits.stationarity = std::max(tol, std::min(scaled, kRelativeStationarityCeiling));
        limits.complementarity = std::max(tol, std::min(scaled, kRelativeComplementarityCeiling));
    }
    return limits;
}

/// @brief The KKT residuals at one point, in the units of the problem they were taken on.
struct SqpKkt {
    /// @brief The largest component of grad L that the bounds near x do not account for.
    double stationarity = 0.0;
    /// @brief The largest violation of a row or a bound.
    double feasibility = 0.0;
    /// @brief The larger of the two that follow.
    double complementarity = 0.0;
    /// @brief The largest |lambda_i(j)| max(0, -cI_j): a violated row adds nothing.
    double row_complementarity = 0.0;
    /// @brief The largest entry of `bound_products`.
    double bound_complementarity = 0.0;
    /// @brief bound_price_product for each variable.
    Vec bound_products;
    /// @brief The largest wrong sign of an inequality multiplier, times max(1, the largest entry of
    ///        its row of Ji). From measure_kkt it is in the caller's units. The sign of a bound's
    ///        multiplier is judged in `stationarity`.
    double dual_sign = 0.0;
    /// @brief grad f + Je^T lambda_e + Ji^T lambda_i, without the multipliers of the bounds.
    Vec grad_lag;
    /// @brief The multipliers of the bounds: the entry of grad_lag where a bound is active, else 0.
    Vec z;

    /// @brief False where x, a multiplier, `grad_lag` or a value that NlpEval::all_finite covers is
    ///        not finite; the residuals are then NaN. evaluate_kkt_without_objective leaves f and
    ///        its gradient out of it.
    bool finite = true;

    /// @brief The larger of stationarity and feasibility; NaN where the stationarity is NaN.
    double residual() const { return std::max(stationarity, feasibility); }

    /// @brief What an optimal point may miss with these multipliers; set by measure_kkt.
    OptimalityLimits limits;
};

/// @brief The multiplier of an active bound times the distance of @p x from that bound, where the
///        component @p g of grad L has the sign that the bound can take up; otherwise 0. Beyond the
///        bound it is 0 too: that is a violation.
inline double bound_price_product(double g, double x, double lo, double up, bool at_lower,
                                  bool at_upper) noexcept {
    if (at_lower && g > 0.0) {
        return g * std::max(0.0, x - lo);
    }
    if (at_upper && g < 0.0) {
        return -g * std::max(0.0, up - x);
    }
    return 0.0;
}

/// @brief What the convergence test says of a point: it passes, it fails only for a bound's
///        multiplier times distance, or it fails for something else.
enum class TestReading { kPasses, kBoundProductsOnly, kFails };

/// @brief The residuals and row values that the result reports of one point, taken while its
///        evaluation is at hand: `finish` can be given a point whose evaluation is gone, and a new
///        one would be a call of the model more.
struct DeclaredDiagnosticsStash {
    /// False where the point had no finite measurement: nothing below holds then.
    bool measured = false;
    /// Whether stationarity and complementarity in `d` were taken; they are NaN where the
    /// multipliers had been replaced before.
    bool duals_measured = false;
    detail::DeclaredDiagnostics d;
    Vec ce, ci;
    /// The multipliers they were taken with. set_result_residuals compares them with the returned
    /// ones and reports the two values only if they agree.
    Vec lambda_i_at, z_at;
    /// The same two values after sweep_negative_face_prices has set the negative inequality
    /// multipliers to 0; only where that changes one.
    bool swept_measured = false;
    Vec lambda_i_swept_at;
    double stationarity_swept = std::numeric_limits<double>::quiet_NaN();
    double complementarity_swept = std::numeric_limits<double>::quiet_NaN();
    /// And with the bound multipliers formed anew from grad L after that; `z_at` where the gradient
    /// of the objective is missing.
    Vec z_reformed;
    double stationarity_reformed = std::numeric_limits<double>::quiet_NaN();
    double complementarity_reformed = std::numeric_limits<double>::quiet_NaN();
};

/// @brief Takes the record above from an evaluation and the measurement at the same point @p x.
/// @param duals_describe_the_measurement False where the caller has replaced the multipliers that
///        @p kkt was formed with: stationarity and complementarity are then NaN.
/// @param bound_activity_tol Within which distance a bound counts as active, as for @p kkt.
DeclaredDiagnosticsStash
stash_declared_diagnostics(const NlpEval &ev, const SqpKkt &kkt, const Vec &x, const Vec &lambda_i,
                           const Vec &lo, const Vec &up, bool duals_describe_the_measurement = true,
                           std::optional<double> bound_activity_tol = std::nullopt);

/// @brief @p z with 0 in the place of entries that are not finite. In a result NaN says "not
///        measured"; a warm start has no such word.
Vec warm_start_prices(const Vec &z);

/// @brief The KKT residuals from an evaluation @p ev at @p x; the model is not called. A bound
///        within @p bound_tol of @p x counts as active.
/// @throws std::invalid_argument if @p x or a multiplier has a wrong size.
SqpKkt evaluate_kkt_over(Index n, Index me, Index mi, const Vec &lo, const Vec &up,
                         const NlpEval &ev, const Vec &x, const Vec &lambda_e, const Vec &lambda_i,
                         double bound_tol);

/// @brief The same with one tolerance for each variable.
/// @throws std::invalid_argument also if @p bound_tol does not have @p n entries.
SqpKkt evaluate_kkt_over(Index n, Index me, Index mi, const Vec &lo, const Vec &up,
                         const NlpEval &ev, const Vec &x, const Vec &lambda_e, const Vec &lambda_i,
                         const Vec &bound_tol);

/// @brief A distance in the caller's units, in the units of a variable that was divided by @p d_j.
inline double engine_activity_tolerance(double caller_tol, double d_j) noexcept {
    return caller_tol / d_j;
}

/// @brief The stationarity in the caller's units: each component of grad L divided by @p obj and
///        its column factor, a bound active by its distance in the caller's units. For reports;
///        `x`, `lo`, `up` and @p k are in the solver's units. NaN where @p k is not finite or a
///        size differs.
/// @param per_var_tol One activity tolerance for each variable, or empty for @p bound_tol.
double caller_unit_stationarity(const SqpKkt &k, const Vec &x, const Vec &lo, const Vec &up,
                                double bound_tol, const Vec &per_var_tol, double obj, const Vec &d);

/// @brief What caller_stationarity_guard finds.
struct CallerStationarityVerdict {
    bool accepted = false;
    /// The largest residual in the caller's units; NaN where the point could not be read.
    double measure = 0.0;
    /// Its variable, or -1.
    Index worst = -1;
    /// bound_price_product for each variable, a bound active by its distance in the caller's units;
    /// to be divided by the objective factor. Empty, and `bound_product` NaN, where the point could
    /// not be read.
    Vec bound_products;
    double bound_product = 0.0;
};

/// @brief Stationarity and complementarity of a point of a scaled solve, tested in the caller's
///        units.
struct CallerOptimalVerdict {
    CallerStationarityVerdict stationarity;
    /// Of rows and bounds, in the caller's units; NaN where the measurement is not finite.
    double complementarity = 0.0;
    bool complementarity_accepted = false;
    bool accepted() const { return stationarity.accepted && complementarity_accepted; }
    /// Of a refused point, what refused it: the larger value if both did. For RefusalWindow.
    double refusal_measure() const {
        if (complementarity_accepted) {
            return stationarity.measure;
        }
        if (stationarity.accepted) {
            return complementarity;
        }
        return std::max(stationarity.measure, complementarity);
    }
};

/// @brief A point with its multipliers, its evaluation and the measurement with these multipliers.
///        References only: nothing is owned.
struct MeasuredPoint {
    const Vec &x;
    const Vec &lambda_e, &lambda_i;
    const NlpEval &ev;
    const SqpKkt &kkt;
};

/// @brief The stationarity test of a scaled solve: accepted where every component of grad L passes
///        in the caller's units. All of @p point, @p lo and @p up are in the solver's units. Where
///        a bound is active the component is tested as for an unscaled solve (bound_stationarity).
///
/// How large the terms of a component are is not considered: a residual that is small against them
/// can belong to a point far from every solution.
/// @param bound_tol Within which distance, in the caller's units, a bound counts as active.
/// @param per_var_tol The same for each variable, in place of @p bound_tol, or empty.
/// @param obj The factor of the objective, 1 where it is not scaled.
/// @param d The column factors: x in the caller's units is d * x.
/// @return Not accepted where a size is wrong, a value is not finite (infinite bounds are legal) or
///        a tolerance or factor is not positive.
CallerStationarityVerdict caller_stationarity_guard(const MeasuredPoint &point, const Vec &lo,
                                                    const Vec &up, double bound_tol,
                                                    const Vec &per_var_tol, double obj,
                                                    const Vec &d, double tol);

/// @brief The regularization delta of the least-squares system in polish_stationarity_multipliers.
///        Its square is 1e-8, the level to which MKL by default lifts a small pivot of a symmetric
///        indefinite matrix.
inline constexpr double kStationarityPolishDelta = 1e-4;
/// @brief How often the solution of that system is refined after the first solve.
inline constexpr int kStationarityPolishRefinementSteps = 2;

/// @brief New multipliers at the same x, by least squares, for a point whose stationarity misses
///        the test. They minimize the residual over the variables away from their bounds, each
///        weighted by the stricter of the solver's and the caller's test. Every equality row takes
///        part, and the inequality rows whose multiplier is positive; the others keep theirs.
///
/// A proposal only: the caller has to measure the point again with them.
/// @return Null where there is none: an input that is not usable, no free variable or no row to
///        move, a factorization or solve that failed, or a negative multiplier of an inequality.
/// @param factorizations If given, 1 is added where a factorization was tried, also one that
///        failed.
/// @param sign_screen False: candidates with a negative inequality multiplier are returned too.
std::optional<std::pair<Vec, Vec>>
polish_stationarity_multipliers(const MeasuredPoint &point, const Vec &lo, const Vec &up,
                                double bound_tol, const Vec &per_var_tol, double obj, const Vec &d,
                                int threads, hven::linear::DensePolicy dense,
                                Index *factorizations = nullptr, bool sign_screen = true);

/// @brief What describe_failing_test reads, in the solver's units.
struct FailingTest {
    const SqpKkt &kkt; ///< at x, finite
    const NlpEval &ev;
    const Vec &x, &lambda_e, &lambda_i, &lower, &upper;
    const Vec &d;                     ///< column factors
    const Vec &bound_tol;             ///< tolerance of each variable for an active bound, or empty
    const ProblemScaling &scaling;    ///< row and objective factors
    const SpMatRM *hessian = nullptr; ///< upper triangle, or null
    OptimalityLimits optimality_tol;
    /// The option itself: `optimality_tol` can be larger, by the relative test.
    std::optional<double> option_optimality_tol;
    double feasibility_tol = 0.0;
};

/// @brief In words for a message, and in the caller's units, which part of the convergence test x
///        fails: the stationarity, else a row or bound, else a multiplier times its slack, else the
///        sign of a multiplier.
/// @return Empty where nothing can be named.
std::string describe_failing_test(const FailingTest &in);

/// @brief How often hessian_free_multipliers solves again after it has dropped rows.
inline constexpr int kHessianFreeMultiplierPasses = 8;

/// @brief Multipliers from first derivatives alone, for an iterate whose Hessian is not finite: by
///        least squares as in polish_stationarity_multipliers, over the equality rows and the
///        inequality rows that are violated or within @p near_active_tol of their bound. Rows with
///        a negative multiplier are dropped and the rest is solved again.
///
/// A proposal only: the caller has to test it.
/// @param measure Measures x with the multipliers given to it.
/// @return Null where no candidate without a negative multiplier was found.
std::optional<std::pair<Vec, Vec>>
hessian_free_multipliers(const NlpEval &ev, const Vec &x, const Vec &lo, const Vec &up,
                         double bound_tol, const Vec &per_var_tol, double obj, const Vec &d,
                         double near_active_tol, int threads, hven::linear::DensePolicy dense,
                         const std::function<SqpKkt(const Vec &, const Vec &)> &measure,
                         Index *factorizations);

/// @brief How many refusals in a row, beyond the first, fill the RefusalWindow.
inline constexpr Index kRefusalStallWindow = 10;
/// @brief By how many machine epsilons, relative to max(1, |x_j|), a component may have moved and
///        still count as unchanged.
inline constexpr double kGuardStasisRoundingFactor = 10.0;
/// @brief Whether no component moved by more than that.
bool guard_x_stationary(const Vec &x, const Vec &x_prev);

/// @brief A refusal counts as progress if its measure is below this share of the best one.
inline constexpr double kRefusalStallFactor = 0.9;

/// @brief Counts the points that pass the convergence test in the solver's units and are refused
///        for their stationarity or complementarity in the caller's, to end a scaled solve that
///        stands still there. A refusal at an x that has moved, or with a measure that fell enough,
///        starts the count anew. A restoration calls reset().
class RefusalWindow {
  public:
    /// @return True if the window is full: the solve ends as stalled.
    bool refuse(double measure, const Vec &x) {
        const bool stationary = prev_valid_ && guard_x_stationary(x, prev_x_);
        prev_x_ = x;
        prev_valid_ = true;
        if (!stationary || measure < kRefusalStallFactor * best_) {
            best_ = measure;
            since_best_ = 0;
            return false;
        }
        return ++since_best_ >= kRefusalStallWindow;
    }
    void reset() {
        best_ = std::numeric_limits<double>::infinity();
        since_best_ = 0;
        prev_valid_ = false;
    }
    Index since_best() const { return since_best_; }

  private:
    double best_ = std::numeric_limits<double>::infinity();
    Index since_best_ = 0;
    Vec prev_x_;
    bool prev_valid_ = false;
};

/// @brief The KKT residuals at @p x, from an evaluation @p ev taken there. The bounds come from the
///        model.
/// @param bound_tol Within which distance a bound counts as active.
/// @param infinite_bound From which size on a bound of the model counts as none; +inf takes every
///        finite value as a bound.
/// @throws std::invalid_argument if @p infinite_bound is not greater than 0 or a size is wrong.
SqpKkt evaluate_kkt(const NlpModel &model, const NlpEval &ev, const Vec &x, const Vec &lambda_e,
                    const Vec &lambda_i, double bound_tol,
                    double infinite_bound = detail::kDefaultInfiniteBound);

/// @brief The same with an evaluation of its own. The solver does not call it.
/// @throws std::invalid_argument also where the model returns arrays of a wrong size.
SqpKkt evaluate_kkt(const NlpModel &model, const Vec &x, const Vec &lambda_e, const Vec &lambda_i,
                    double bound_tol, double infinite_bound = detail::kDefaultInfiniteBound);

/// @brief The QP of the step p at @p x, without a trust region: the objective and the rows
///        linearized from @p ev, the exact Hessian of the Lagrangian for these multipliers, and the
///        bounds shifted by x. The multipliers of its solution are those of the nonlinear problem,
///        with the same signs.
/// @param ev Taken at @p x and finite; this is not checked.
/// @param obj_scale A factor for the gradient and the Hessian of the objective.
/// @param infinite_bound As for evaluate_kkt; in the QP only +-inf means no bound.
/// @throws std::invalid_argument if @p infinite_bound is not greater than 0.
QpProblem build_subproblem(const NlpModel &model, const NlpEval &ev, const Vec &x,
                           const Vec &lambda_e, const Vec &lambda_i, double obj_scale = 1.0,
                           double infinite_bound = detail::kDefaultInfiniteBound);

/// @brief The same with an evaluation of its own. The solver does not call it.
/// @throws std::invalid_argument also where the model returns arrays of a wrong size.
QpProblem build_subproblem(const NlpModel &model, const Vec &x, const Vec &lambda_e,
                           const Vec &lambda_i, double obj_scale = 1.0,
                           double infinite_bound = detail::kDefaultInfiniteBound);

/// @brief By how much the model of the objective falls over the step @p p; negative where it rises.
/// @throws std::invalid_argument if @p p has a wrong size.
double predicted_decrease(const QpProblem &qp, const Vec &p);

/// @brief A first working set for a cold start: the inequality rows and bounds that are active
///        within @p feas_tol, or violated, at the step 0. @p rows and @p bounds return how many
///        there are.
/// @return False if there are none.
bool crash_basis_seed(const QpProblem &qp, double feas_tol, QpSolution &seed, Index &rows,
                      Index &bounds);

/// @brief The same with the sizes and the bounds of the solver's own problem. No evaluation is
///        made.
SqpKkt evaluate_kkt(const AssemblyEvalSeam &seam, const NlpEval &ev, const Vec &x,
                    const Vec &lambda_e, const Vec &lambda_i, double bound_tol);

/// @brief Whether a failed subproblem may be solved again in another way (RetryRung): it ended with
///        kNumericalError, kIterationLimit or an inexact answer that was refused, and its point is
///        finite and inside the bounds of @p qp.
/// @param bound_tol By how much the point may miss a bound.
bool qp_failure_is_retryable(const QpProblem &qp, const QpSolution &qs, double bound_tol);

/// @brief The ways to solve a failed subproblem again, in the order in which they are tried. The
///        values are bits of a set.
enum class RetryRung : std::uint8_t {
    kNone = 0,
    kShrink = 1,         ///< a smaller trust region
    kCold = 2,           ///< a cold start, unless take_left_end gives another one
    kAlgebra = 4,        ///< the active-set engine with its other algebra
    kRegularization = 8, ///< the active-set engine with that of retry_regularization()
};
inline constexpr double kRetryRegularizationFactor = 100.0;
inline constexpr double kRetryRegularizationCap = 1e-4;

/// @brief What choose_retry_rung reads of a failed solve.
struct RetryRungInputs {
    std::uint8_t used = 0;      ///< what was tried since the last answer, as RetryRung bits
    bool window_active = false; ///< the trust region limited the step
    /// The largest component of the step: 0 where it is not usable, infinite where it is not known.
    double step_inf = 0.0;
    double shrunk_radius = 0.0;            ///< the next smaller radius
    bool warm_nonempty = false;            ///< the solve had a start of its own
    bool walk_owned = true;                ///< the active-set engine solved it
    bool dependent_or_zero_motion = false; ///< it ended at dependent rows or without motion
    double primal_regularization = 0.0;    ///< the option's value
};

/// @brief The first way that was not tried yet and can change the answer; kNone if none is left.
RetryRung choose_retry_rung(const RetryRungInputs &in);

/// @brief The primal regularization of RetryRung::kRegularization.
double retry_regularization(double primal_regularization);

/// @brief How much a point violates rows and bounds, in the solver's units and, on a scaled solve,
///        in the caller's too: the convergence test asks for both. A NaN is never within a
///        tolerance and never an improvement.
struct FeasibilityGates {
    double engine = std::numeric_limits<double>::quiet_NaN();
    double caller = std::numeric_limits<double>::quiet_NaN();
    bool caller_guard = false;

    bool engine_within(double tol) const { return engine <= tol; }
    /// True also on a solve that is not scaled.
    bool caller_within(double tol) const { return !caller_guard || caller <= tol; }
    /// Whether the point violates its rows: @p h is above @p tol, or the violation in the caller's
    /// units is.
    bool off_rows(double h, double tol) const { return h > tol || !caller_within(tol); }
    /// What the convergence test calls feasible.
    bool within(double tol) const { return engine_within(tol) && caller_within(tol); }
    /// The value that the result reports (SolveResult::feasibility).
    double reported() const { return caller_guard ? caller : engine; }
    /// What a point must satisfy to be reported by a restoration that failed.
    bool no_worse_than(const FeasibilityGates &entry) const {
        return reported() <= entry.reported();
    }
    /// Whether a restoration from @p entry has succeeded: each measure is below that of @p entry or
    /// within @p tol.
    bool improves_on(const FeasibilityGates &entry, double tol) const {
        return (engine < entry.engine || engine <= tol) &&
               (!caller_guard || caller < entry.caller || caller <= tol);
    }
};

/// @brief Whether the solve ends with the failure of its subproblem instead of a restoration: the
///        engine failed, without a proof of infeasibility, at a point that is feasible.
bool subproblem_failure_at_feasible_point_applies(QpStatus qp_status, bool feasible);

/// @brief Whether a solve whose trust region has reached its least radius ends there: the point is
///        feasible and the model promises no more than rounding in @p f. A NaN in @p pred gives
///        false.
bool trust_region_floor_exit_applies(bool feasible, double f, double pred);

/// @brief Moves the step @p x into the bounds of @p qp and into the trust region, which is left out
///        where the two have no common point.
/// @return True if a component changed.
bool project_onto_subproblem_box(const QpProblem &qp, double window, Vec &x);

/// @brief What project_step_onto_box has changed.
struct BoxProjectedStep {
    /// A component of the step was cut.
    bool step_changed = false;
    /// The trial point is not the sum x + p: the step was cut, or the sum was rounded to a value
    /// outside a bound.
    bool point_changed = false;
    /// The largest cut, relative to the largest component of the step.
    double relative_change = 0.0;
};

/// @brief Cuts the step @p p to the bounds around @p x and forms the trial point. The trial point
///        is within the bounds exactly, not only to rounding. Where nothing is cut, @p p stays as
///        it is. A component that is NaN stays NaN: the caller has to refuse it.
/// @throws std::invalid_argument if the sizes differ.
BoxProjectedStep project_step_onto_box(const Vec &x, const Vec &lo, const Vec &up, Vec &p,
                                       Vec &x_trial);

/// @brief Whether an end with this status and reason may still be reported as kAcceptable, if its
///        point passes the acceptable tolerances. Not for limits, interrupts, kInfeasible or values
///        that are not finite: there the caller has to see the cause.
bool sqp_exit_is_labelable(SolveStatus status, StopReason reason);

/// Whether the convergence test asks for the sign of the inequality multipliers. Off only in a
/// build that measures what this part of the test does.
#ifdef HVEN_MEASURE_NO_NLP_DUAL_SIGN
inline constexpr bool kNlpDualSignConjunct = false;
#else
inline constexpr bool kNlpDualSignConjunct = true;
#endif

/// @brief The part of the convergence test that asks for the sign of the inequality multipliers.
inline bool dual_sign_within(const SqpKkt &kkt, double tol) noexcept {
    return !kNlpDualSignConjunct || kkt.dual_sign <= tol;
}

/// @brief The stationarity test in the units of the solve. The one in the caller's units is
///        caller_stationarity_guard.
inline bool stationarity_within(const SqpKkt &kkt, double tol) noexcept {
    return kkt.stationarity <= tol;
}

/// @brief Why a point may not be reported as kInfeasible.
enum class InfeasibleExitFault {
    kNone,           ///< none found; that alone does not allow the report
    kNotMeasured,    ///< a size is wrong or a value not finite
    kNoViolation,    ///< no row is violated by more than twice the tolerance
    kRowMultipliers, ///< a row's multiplier does not fit its violation
    kSlope,          ///< the violation still has a slope within the bounds
    kSlopeOfRest,    ///< the slope is not small against the violation left
    kBoundPrices,    ///< the bounds' multipliers do not fit the slope
    kSlopeOfActive,  ///< found by the second-order check: the multipliers rest on a row that is
                     ///< neither violated nor active, or leave out one that is violated
    kRounding,       ///< the violation may be rounding in the values of the rows
    kNotChecked,     ///< the second-order check was due and did not run
};

/// @brief Whether the multipliers show that @p x is a stationary point of the total violation of
///        all rows within the bounds. Tested at the point alone, whatever led to it.
///
/// kInfeasible needs more than this: a second-order check that ran and did not object, a violation
/// that rounding does not explain, and no feasible point held (decide_restoration_status).
///
/// Each violated row must have a multiplier of size 1 with the sign of its violation and every
/// other row one of size at most 1, for an inequality not negative and 0 away from its limit; and
/// the slope that these multipliers give must vanish up to the multipliers @p z of the bounds. It
/// must also be small against the violation that is left (relative_end_test.h).
///
/// A proof that the linearized constraints have no solution does not replace this test: a feasible
/// point can still lie farther away.
///
/// Violated means by more than twice @p feasibility_tol: a restoration can leave up to that much on
/// a row without a multiplier (kCertificateViolationMargin).
/// @param rows The rows in the caller's units, the columns of their Jacobians in the solver's, as
///        @p x, @p lo and @p up. The objective is not read.
/// @param column_factors Null where the solve ran in the caller's units; else its column factors,
///        or ones where only rows were scaled.
/// @param column_units The column factors, or null where there are none.
InfeasibleExitFault infeasible_exit_fault(NlpEval rows, const Vec &x, const Vec &lo, const Vec &up,
                                          const Vec &lambda_e, const Vec &lambda_i, const Vec &z,
                                          double feasibility_tol, double optimality_tol,
                                          const Vec *column_factors,
                                          const Vec *column_units = nullptr);

/// @brief The same in words, for a message; empty for kNone.
const char *infeasible_exit_fault_words(InfeasibleExitFault fault);

/// @brief The tolerances of the acceptable status, each raised to that of the convergence test
///        where it is smaller.
SqpTerminationOptions effective_acceptable_tolerances(const SqpOptions &opts);

/// @brief Whether a returned point passes the acceptable tolerances. On a scaled solve
///        acceptable_in_caller_units has to agree.
/// @param kkt In the solver's units.
/// @param feasibility_e The violation of the equality rows, in the caller's units.
/// @param feasibility_i That of the inequality rows and bounds, in the caller's units.
/// @param t From effective_acceptable_tolerances.
/// @return False also where a value is NaN.
bool sqp_point_acceptable(const SqpKkt &kkt, double feasibility_e, double feasibility_i,
                          const SqpTerminationOptions &t);

// --- The semismooth-Newton engine ---

/// @brief By how much an answer of the semismooth-Newton engine may miss the trust region, as a
///        multiple of `fb_tol`.
inline const double kSsnTrViolationFactor = 2.0 * detail::kSsnComplementarityFactor;

/// @brief Whether an answer of the semismooth-Newton engine can be taken as the step: optimal,
///        finite and, up to that tolerance, within the trust region.
/// @param fb_tol The SsnOptions::fb_tol of that solve.
bool ssn_exit_is_a_usable_step(const SsnResult &res, double fb_tol);

/// @brief A usable answer of the semismooth-Newton engine as a QpSolution with status kOptimal.
QpSolution ssn_result_to_qp_solution(const SsnResult &res, const QpExperimental &experimental);

/// @brief Sets the negative inequality multipliers to 0. Adds their number and the largest of them
///        to `ssn_sign_swept` and `ssn_sign_sweep_max`, over all calls.
void sweep_negative_face_prices(Vec &lambda_i, SsnCounters &counters);

/// @brief The bound multipliers of a QP answer, as a start can carry them: 0 in the place of one
///        with the wrong sign for the side named in @p bound_state or for a side that @p qp does
///        not have. The active-set engine can return such signs, and a start takes the sign for the
///        side.
/// @param bound_state May be empty: then the sign alone names the side.
/// @return @p z unchanged where its size is not that of @p qp.
Vec project_seeded_bound_prices(const Vec &z, const std::vector<BoundState> &bound_state,
                                const QpProblem &qp);

/// @brief The start of the semismooth-Newton engine from the answer of an earlier subproblem; an
///        empty one if @p seed is null.
SsnStart ssn_start_from_qp_seed(const QpSolution *seed, const QpProblem &qp);

/// @brief A start of the interior-point engine with the multipliers of @p certified and nothing
///        else: for the subproblem after one whose suspected infeasibility was disproved.
IpqpSeed build_ipqp_disproval_seed(const QpSolution &certified, const QpProblem &qp);

/// @brief The `fb_tol` of the semismooth-Newton engine, derived from the smaller of the two
///        tolerances.
double ssn_fb_tol_for(double kkt_tol, double feas_tol);

/// @brief Adds the factorizations and analyses of an attempt with the semismooth-Newton engine to
///        the counts of the solve. Its iterations are not added.
void charge_ssn_subproblem_cost(SqpCounters &total, const SsnResult &res);

/// @brief Adds the work of a refinement whose answer was refused, its factorizations also to
///        @p ssn_budget_charge, which counts towards the budget of the solve.
void charge_refused_face_refinement(SqpCounters &total, const QpSolution &refined,
                                    Index &ssn_budget_charge);

/// @brief Counts for the row of an iteration which inequality rows and bounds its QP answer names
///        active, and how many changed since the last answer.
/// @param prev_ineq_active Of the last answer; a missing entry counts as not active.
/// @param prev_bound_state The same for the bounds.
/// @param slack Work space of the caller.
/// @param row Its counts are added to; only `active_set_delta` is set.
/// @throws std::invalid_argument if @p qp has sides or columns of a wrong size.
void census_major_activity(const QpProblem &qp, const QpSolution &qs,
                           const std::vector<bool> &prev_ineq_active,
                           const std::vector<BoundState> &prev_bound_state, Vec &slack,
                           SqpMajorRow &row);

/// @brief Adds the counts of one subproblem to those of the solve; of a peak the larger one is
///        kept.
void accumulate_ssn_counters(SsnCounters &total, const SsnCounters &one);

/// @brief The same for the interior-point engine. Not every field is a sum.
void accumulate_ipqp_counters(IpqpCounters &total, const IpqpCounters &one);

/// @brief Adds work and diagnostics of a QP answer to the counts of the solve, not every field.
void accumulate_qp_counters(SqpCounters &total, const QpCounters &one);

/// @brief Adds the counts of the active-set engine's guards against cycling.
void accumulate_cycle_proof_counters(SqpDiagnosticCounters &total, const QpCounters &one);

/// @brief The same from the counts of a restoration phase.
void accumulate_cycle_proof_counters(SqpDiagnosticCounters &total,
                                     const SqpDiagnosticCounters &one);

/// @brief Adds the counts of the certificate at the end of a QP solve.
void accumulate_terminal_certificate_counters(TerminalCertificateCounters &total,
                                              const QpCounters &one);

/// @brief The same from the counts of a restoration phase.
void accumulate_terminal_certificate_counters(TerminalCertificateCounters &total,
                                              const TerminalCertificateCounters &one);

/// @brief The same from a refinement on the face to the counts of the answer that it refined,
///        whether or not it is used.
void fold_terminal_certificate_counters(QpCounters &dst, const QpCounters &one);

/// @brief Whether an answer of the interior-point engine can be taken as the step. With a
///        quasi-Newton Hessian that says nothing about the curvature of the problem.
/// @param opts With the tolerances that the engine ran under.
bool ipqp_exit_is_a_usable_step(const IpqpResult &res, const QpOptions &opts,
                                const IpqpOptions &iopts);

/// @brief A usable answer of the interior-point engine as a QpSolution with status kOptimal.
QpSolution ipqp_result_to_qp_solution(const IpqpResult &res, const QpExperimental &experimental);

/// @brief Adds the work of an answer that is given up to the counts of the solve.
void charge_ipqp_subproblem_cost(SqpCounters &total, const IpqpResult &res);

/// @brief The result of an elastic ladder: the relaxed QP solved at rising weights of the
///        violation. A rung is one of these solves; the fields speak of the rung that is handed
///        back unless they say otherwise.
struct ElasticLadderReport {
    ElasticQp elastic;     ///< the relaxed QP, with the last weight
    QpSolution qs_e;       ///< its answer, with the slacks
    Vec p_elastic;         ///< the step without the slacks; 0 if not optimal
    double slack_l1 = 0.0; ///< the violation that the slacks admit
    /// By how much the answer misses the rows of the relaxed QP itself. With `slack_l1` it bounds
    /// the violation of the linearized rows at the step.
    double rung_residual_l1 = 0.0;
    /// Optimal, and that bound is within the feasibility tolerance, in the caller's units.
    bool closed = false;
    /// Closed, and the answer was not one that the rule for inexact answers refuses: its
    /// multipliers are then those of the subproblem itself.
    bool prices_verified = false;
    /// The rule for inexact answers refused it, and it was taken for its step alone.
    bool taken_for_step = false;
    /// `closed` read in the solver's units.
    bool closed_in_solver_units = false;
    /// Optimal, and the step lowers the violation of the linearized rows by enough to count: by the
    /// feasibility tolerance, or, where ElasticSeedSource::approach_from is given, by a share of
    /// that violation.
    bool reduced = false;
    bool promises_f = false; ///< optimal, and the model of the objective falls
    /// Whether the step can be taken: closed, reduced, or promises_f. With approach_from the last
    /// one counts only where the rows are met at the iterate. Elsewhere a step that does not
    /// approach them could be followed by others without end.
    bool usable = false;
    /// Whether a larger weight is not expected to lower the violation further. Either the
    /// multiplier stop has proved it (LeastViolationTest, at any weight), or the rung ran at the
    /// largest weight and has nearly the violation of the one before, or none was before it; this
    /// is no proof. It does not say that the step is of no use: that is `usable`.
    bool weight_exhausted = false;
    QpStatus qp_status = QpStatus::kOptimal;
    Index qp_minor_iters = 0; ///< of this rung, as the next
    Index qp_factorizations = 0;
    double step_norm = 0.0; ///< the largest component of `p_elastic`
    /// The weight of the first rung.
    double rho_0 = 0.0;
    /// Rungs after the first.
    Index rungs_climbed = 0;
    /// The weight of the last rung.
    double rho_final = 0.0;
    /// Whether the weight that the evidence asked for was cut (run_elastic_ladder). From
    /// certified_feasibility_fallback also if only its first attempt was cut.
    bool rho0_ceiling_hit = false;
    /// The work of all rungs, from certified_feasibility_fallback that of both attempts.
    Index total_minor_iters = 0;
    Index total_factorizations = 0;
};

/// @brief The row for an elastic ladder in the history and the trace.
[[nodiscard]] SqpElasticLadderRow make_elastic_ladder_row(const ElasticLadderReport &report,
                                                          SqpElasticEntry entry,
                                                          QpStatus main_status, bool usable);

/// @brief Where the first rung of a ladder takes its start from, and what its steps must do.
///        Nothing is owned.
struct ElasticSeedSource {
    /// The answer "infeasible" of the same subproblem, or another failed one: its active set is the
    /// start. Null: none.
    const QpSolution *failed = nullptr;
    /// What the interior-point engine has left of its suspicion: the rows and bounds active at its
    /// point of least violation are the start. Goes before `failed`.
    const IpqpInfeasibilityEvidence *evidence = nullptr;
    /// Given if a step that leaves rows open must approach them: the largest violation at the
    /// iterate, in the solver's units.
    std::optional<double> approach_from = std::nullopt;
    /// Given if the QP has fewer rows than the model: with `approach_from`, an approach is then
    /// measured over all rows of this evaluation.
    const NlpEval *all_rows = nullptr;
};

/// @brief What the kernel engine did in a solve with the subproblems beside the main one. asked =
///        optimal + inexact + infeasible + the sum of `refused`.
struct SideKernelCounts {
    Index asked = 0;
    Index optimal = 0;
    Index inexact = 0; ///< accepted ones
    Index infeasible = 0;
    std::array<Index, static_cast<std::size_t>(KernelQpRefusal::kCount)> refused{};
    Index warm = 0;       ///< of `asked`, those started from the labels of an earlier solve
    Index iterations = 0; ///< with those of refused answers, as the next
    Index factorizations = 0;
};

/// @brief The same for the rungs of the elastic ladders. A rung has a feasible point by
///        construction, so "infeasible" is a failure there and says nothing of the problem.
struct ElasticKernelCounts : SideKernelCounts {
    /// Of `inexact`: refused by the rule, but taken for the step.
    Index taken_refused = 0;
    /// Ladders that a rung without an answer ended: with the answer of the rung before, or without
    /// any.
    Index ended_by_last_answer = 0;
    Index ended_without_answer = 0;
    /// First rungs started from the end of the failed main QP, and those for which that start was
    /// refused.
    Index started_from_failed = 0;
    Index failed_end_refused = 0;
};

/// @brief The kernel engine for the rungs of a ladder.
struct ElasticRungKernel {
    KernelQpAdapter &adapter; ///< not that of the main subproblem: a rung has another shape
    const std::atomic<bool> *stop = nullptr;
    ElasticKernelCounts &counts;
    std::optional<std::chrono::steady_clock::time_point> deadline;
    double row_limit = 0.0; ///< the tolerance of a rung's rows; 0: that of the options
    /// Where the main QP ended as infeasible, for the first rung; or null.
    const kernel::KernelStart *failed_end = nullptr;
};

/// @brief What an elastic ladder needs of the solver. By default the active-set engine solves the
///        rungs.
struct ElasticLadderServices {
    /// For one line for each rung; the kernel engine writes none.
    TraceSink *trace = nullptr;
    /// If given, this interior-point engine solves the rungs. Its own options must have an infinite
    /// trust region: a finite one would limit the slacks.
    IpqpEngine *tier = nullptr;
    /// Given with a quasi-Newton Hessian, which the subproblem itself does not carry.
    QnLiftBridge *qn = nullptr;
    /// How accurately the active-set engine is to meet the rows (QpSolveOverrides); by default no
    /// demand.
    double row_accuracy_cap = std::numeric_limits<double>::infinity();
    Index row_accuracy_eq_rows = -1;
    /// For the rule for inexact answers, on a scaled solve.
    const DualSignUnits *dual_sign_units = nullptr;
    /// Notes the exceptions that were taken for failed rungs; or null.
    InnerFailures *failures = nullptr;
    /// Given if the multiplier stop is on (LeastViolationTest); counts what it did.
    ElasticStopCounts *stop = nullptr;
    /// If given, the kernel engine solves the rungs; goes before `tier`.
    /// certified_feasibility_fallback does not use it.
    ElasticRungKernel *kernel = nullptr;
    /// The units of the caller's rows, on a scaled solve.
    const CallerRowUnits *row_units = nullptr;
};

/// @brief Solves the relaxed subproblem at rising weights and judges the last answer. A seed of a
///        wrong size counts as none.
/// @param window The trust region around the step 0; infinite for none.
/// @param out The work and the counts of each rung are added.
/// @param rho_0_override The weight of the first rung, moved into the range of the ladder. Without
///        one it is taken from the evidence, with two limits: some rungs below the largest weight,
///        and a share of 1 / the dual regularization.
/// @throws std::invalid_argument if @p window is negative or NaN, or @p rho_0_override is not
///        greater than 0.
ElasticLadderReport run_elastic_ladder(QpEngine &engine, const QpProblem &qp,
                                       const ElasticSeedSource &seed, double window,
                                       const SqpOptions &opts, SqpCounters &out,
                                       std::optional<double> rho_0_override = std::nullopt,
                                       const ElasticLadderServices &services = {});

/// @brief Answers a subproblem that the interior-point engine has given up. With evidence of
///        infeasibility first an elastic ladder that starts from it; if that has no answer, once
///        more from the lowest weight; then the subproblem itself on the active-set engine from a
///        cold start. Without evidence only the last.
/// @param ev Not read, nor is @p seed.
/// @param overrides For the active-set engine; the accuracy of the rows also for the rungs.
/// @param window The trust region of the subproblem.
/// @param row Two numbers of the evidence are noted here.
/// @param fallback_report The report of the ladder if the answer returned is the ladder's; else
///        empty.
/// @param verdict Set at each call, for the caller to write to the trace.
/// @param services For the ladder; its `kernel` is not used.
/// @return With the ladder's step the status is kInfeasible if that step cannot be used; that is no
///        proof of infeasibility, but sends the caller to its elastic branch.
/// @throws std::invalid_argument if @p window is negative or NaN.
QpSolution certified_feasibility_fallback(QpEngine &engine, const QpProblem &qp, const NlpEval &ev,
                                          const QpSolution *seed,
                                          const IpqpInfeasibilityEvidence &evidence,
                                          const QpSolveOverrides &overrides, const SqpOptions &opts,
                                          double window, SqpCounters &out, SqpMajorRow &row,
                                          std::optional<ElasticLadderReport> &fallback_report,
                                          SqpFallbackVerdictTraceEvent &verdict,
                                          const ElasticLadderServices &services = {});

// --- Adaptive dual regularization (set_qp_overrides, sqp_subproblem.cpp) ---
//
// kAdaptiveMuKappa * residual^1.5 at the current iterate, kept between the two limits and rounded
// to a power of 10. The first iteration takes the upper limit, which is an option.

inline constexpr double kAdaptiveMuKappa = 1.0;
/// @brief The lower limit.
inline constexpr double kAdaptiveMuMin = 1e-12;
/// @brief The default of SqpOptions::advanced.adaptive_dual_regularization_max.
inline constexpr double kAdaptiveMuMax = 1e-8;

// --- How accurately a QP has to meet its rows ---
//
// A step p whose linearized violation is at most kappa times the violation h at the iterate, with
// kappa < 1, lowers an h > 0 to first order (the condition of an inexact SQP step: Byrd, Curtis and
// Nocedal, SIAM J. Optim. 19 (2008) 351-369). With kappa below kFunnelBeta the funnel can accept it
// at a small radius. Used only with the option qp.converged_refinement and not in a restoration
// phase, where h is not the violation of the problem. See docs/notes/2026-12-row-accuracy.md.

/// @brief The kappa above, between 0 and kFunnelBeta. A published value; the same note compares it
///        with 0.01 and 0.5.
inline constexpr double kRowAccuracyKappa = 0.1;

/// @brief The limit kappa * @p h; infinite, which is no demand, where @p h is negative or not
///        finite.
inline double row_accuracy_cap_of(double h) {
    return (h >= 0.0 && h < std::numeric_limits<double>::infinity())
               ? kRowAccuracyKappa * h
               : std::numeric_limits<double>::infinity();
}

/// @brief The iterate that the solve left last by a step along negative curvature.
struct LeftIterate {
    double f = 0.0;    ///< the objective there, scaled as in the solve
    double fall = 0.0; ///< the fall that the model promised from there
};
/// @brief Whether the solver may look for such a step again at an iterate with the objective @p f:
///        it must be lower than at the one left last, by at least the share kFunnelSigma of the
///        fall promised there. The values at the iterates left therefore fall strictly.
[[nodiscard]] bool may_leave_again(double f, const LeftIterate &left);

/// @brief What the second-order check at an optimal end has found (SqpSolverImpl::ask_at_end). None
///        of these is a statement about the nonlinear problem: the Hessian has computed multipliers
///        in it, and terms of higher order are not seen.
enum class EndWord : std::uint8_t {
    kNotAsked, ///< the solve has no such check, or did not end as optimal
    /// The subproblem at the returned x was solved, and its step does not go down by curvature.
    /// Unless it was certified, this rests on a factorization in double precision, which can pass
    /// by rounding (EndCheckCounts::unproved).
    kQpPassed,
    /// Not solved: the Hessian is diagonal without a negative entry, and no inequality multiplier
    /// is negative.
    kDiagonalNotAsked,
    kNotVerified,  ///< no answer that says anything, or no budget left
    kNotEvaluated, ///< the Hessian could not be evaluated, or is not finite
    kWayDownLeft,  ///< a way down was found, and the solve ends here all the same
    kGoesOn,       ///< no end: the way down is tried as a step
};
/// @brief Whether the check has passed or was not needed.
[[nodiscard]] constexpr bool nothing_found(EndWord w) {
    return w == EndWord::kQpPassed || w == EndWord::kDiagonalNotAsked;
}
/// @brief The counts of these checks in one solve.
struct EndCheckCounts {
    Index convex = 0; ///< ends with kDiagonalNotAsked
    Index asked = 0;  ///< solves by the kernel engine, refused ones too
    Index iterations = 0;
    Index factorizations = 0;
    Index passed = 0;                  ///< of them, those with kQpPassed
    Index passed_with_step = 0;        ///< of these, those with a step that is not 0
    Index trials = 0;                  ///< answers that became a trial step
    Index left = 0;                    ///< ends that the solve has left by such a step
    Index withheld = 0;                ///< ways down not tried, by may_leave_again
    bool kept_end_returned = false;    ///< the solve went on, and the end it left is returned
    EndWord word = EndWord::kNotAsked; ///< on the returned point, if that is optimal
    /// With kQpPassed: no certificate, and the caller has not declared H convex. For the message
    /// only.
    bool unproved = false;
    /// The objective, in the caller's units, of the end left last, if that is not returned.
    std::optional<double> f_left_behind;
    bool still_falling = false; ///< the last step reached the lowest objective since then
};
/// @brief The part of the result's message on these checks; empty where there is nothing to say.
///        With another status than kOptimal it is about the end that was left.
[[nodiscard]] std::string end_clause(const EndCheckCounts &end, SolveStatus status);

/// @brief Whether the solve returns the optimal end it has just reached, with the objective @p f,
///        and not the one it had left. It does if @p f is lower, and, where the check has found
///        nothing at the new end, also if @p f is higher by no more than the feasibility tolerance
///        can move the objective (@p moves and @p kept_moves, the smaller of the two).
[[nodiscard]] bool new_end_is_returned(double f, bool found_nothing, double moves, double kept_f,
                                       double kept_moves);

/// @brief What the kernel engine did with the main subproblems of a solve. asked = optimal +
///        inexact + infeasible + the sum of the refused_*.
struct MainKernelCounts {
    Index asked = 0;
    Index optimal = 0;
    Index inexact = 0; ///< accepted ones
    Index infeasible = 0;
    Index infeasible_in_window = 0; ///< of them, where the trust region cuts the bounds
    Index refused_stopped = 0;      ///< by the stop flag or the time limit
    Index refused_limit = 0;
    Index refused_unproved = 0;    ///< infeasible without a proof
    Index refused_uncertified = 0; ///< the point failed its feasibility tests
    Index refused_basis = 0;
    Index refused_inexact = 0;
    Index refused_worse_than_zero = 0; ///< above the value of the step 0, twice
    Index refused_other = 0;           ///< exceptions included
    Index zero_unproved = 0; ///< answers above the value of the step 0, which misses a row
    Index warm = 0;          ///< of `asked`, those started from the labels of an earlier solve
    Index iterations = 0;    ///< with those of refused answers, as the next
    Index factorizations = 0;
    // The last points of refused answers: how many there were, how many were tried, how many taken.
    Index last_points = 0;
    Index last_points_judged = 0;
    Index last_points_accepted = 0;
    // Where the second order is not verified: how often a row or bound was released for its
    // curvature, and the answers that leave a way down, or only ways of length 0. The two flags are
    // of the last subproblem; forget_way_down clears them.
    Index descents_released = 0;
    Index descents_left = 0;
    Index descents_blocked = 0;
    Index descents_withheld = 0; ///< subproblems without the search, by may_leave_again
    bool descent_left = false;
    bool descent_blocked = false;
    /// The solve ended as optimal at an x where a subproblem had found a way down that no trial
    /// step could use.
    bool way_down_refused = false;
    /// For a move of x by another step than the kernel engine's.
    void forget_way_down() { descent_left = descent_blocked = false; }
    /// The check at the end; its work is not in the numbers above.
    EndCheckCounts end;
};

/// @brief The counts of one sub-solve of a restoration phase. They are in none of the kernel counts
///        of the solve that asked for the phase.
struct RestorationRunKernelCounts {
    MainKernelCounts main;
    ElasticKernelCounts elastic;
    SideKernelCounts correction;
    /// Whether it could still change to the regularized curvature.
    bool can_switch = false;
};

/// @brief The SQP solver behind the public handle SqpSolver: a trust-region method whose
///        subproblems are QPs. The members are defined in src/sqp/driver/; the README there says
///        which file has what.
///
/// One object runs one solve at a time. Between solves it keeps its options, the QP engines, the
/// callback, the trace sink and the ledger. A restoration phase is solved by a second object of
/// this class.
class SqpSolverImpl {
  public:
    /// @brief A solver with these options.
    /// @throws std::invalid_argument if validate() refuses them; no engine has been built then.
    explicit SqpSolverImpl(const SqpOptions &opts);

  private:
    /// @brief Returns @p opts after validate(). For the first member of the initializer list.
    static const SqpOptions &validated(const SqpOptions &opts);

    /// @brief Marks the constructor for the solver of a restoration phase. It is private: no other
    ///        code can build such a solver.
    struct RestorationSubDriverTag {
        explicit RestorationSubDriverTag() = default;
    };

    // @brief The solver of a restoration phase. It starts no restoration of its own, which bounds
    //        the nesting at one, and builds no console.
    SqpSolverImpl(const SqpOptions &opts, RestorationSubDriverTag);

  public:
    // Neither copied nor moved: the handle moves the pointer to it.
    SqpSolverImpl(const SqpSolverImpl &) = delete;
    SqpSolverImpl &operator=(const SqpSolverImpl &) = delete;
    SqpSolverImpl(SqpSolverImpl &&) = delete;
    SqpSolverImpl &operator=(SqpSolverImpl &&) = delete;

    ~SqpSolverImpl();

    // --- Choice of the engine, and what the last solve reports beside its result ---

    /// @brief For tests and measurements: set_options() with the option sqp.active_set_kernel set
    ///        to @p on. The kernel engine then solves all subproblems and the active-set engine
    ///        none (kernel_alone).
    /// @throws As set_options().
    void use_active_set_kernel(bool on);
    /// @brief What the kernel engine did with the main subproblems of the last solve; all 0 if it
    ///        was not used.
    const MainKernelCounts &kernel_counts() const noexcept { return kernel_counts_; }
    /// @brief The same for the rungs of the elastic ladders.
    const ElasticKernelCounts &elastic_kernel_counts() const noexcept {
        return elastic_kernel_counts_;
    }
    /// @brief The same for the second-order corrections.
    const SideKernelCounts &correction_kernel_counts() const noexcept {
        return correction_kernel_counts_;
    }
    /// @brief The same for each sub-solve of the last solve's restoration phases, in their order.
    const std::vector<RestorationRunKernelCounts> &restoration_kernel_counts() const noexcept {
        return restoration_kernel_counts_;
    }

    /// @brief What the multiplier stop of the elastic ladders did in the last solve
    ///        (LeastViolationTest); all 0 where it was off.
    const ElasticStopCounts &elastic_stop_counts() const noexcept { return elastic_stop_counts_; }

    /// @brief Why the last solve ended; kException if an exception left it.
    StopReason last_stop_reason() const noexcept { return last_stop_reason_; }
    /// @brief The words for that reason in the result's message, or empty.
    const std::string &last_stop_detail() const noexcept { return stop_detail_; }
    /// @brief Why the residuals of the returned point could not be measured, if the last solve has
    ///        kept its status all the same; else empty.
    const std::string &last_unmeasured_reason() const noexcept { return unmeasured_reason_; }
    /// @brief After a kInfeasible that is not certified: a length by which every solution of the
    ///        linearized constraints is away from the returned point in some variable, in a
    ///        direction without a bound. Empty if none was proved
    ///        (detail::LinearizedInfeasibility::distance).
    const std::string &last_proved_distance() const noexcept { return proved_distance_; }
    /// @brief For the message of an optimal @p result: that it holds by the relative test only, and
    ///        with which multiplier. Empty otherwise.
    std::string relative_test_clause(const SqpResult &result) const;
    /// @brief The exceptions in the last solve, those of a restoration phase included, that were
    ///        answered as failed inner solves (inner_boundary.h).
    const detail::InnerFailures &inner_failures() const noexcept { return inner_failures_; }
    /// @brief What a solve had reached that an exception has left, with status kInterrupted and in
    ///        the caller's units. Empty if there was nothing yet. It can be taken once.
    SqpResult take_interrupted_result();
    /// @brief See SqpSolver::last_result().
    const SqpResult &last_result() const noexcept { return last_result_; }
    /// @brief For the public handle: sets last_result() and drops what take_interrupted_result()
    ///        would give.
    void set_last_result(SqpResult result) {
        last_result_ = std::move(result);
        interrupted_ready_ = false;
    }
    /// @brief For the public handle: notes that an exception, described by @p what, ended the call.
    void note_exception_stop(std::string what) noexcept {
        last_stop_reason_ = StopReason::kException;
        stop_detail_ = std::move(what);
        unmeasured_reason_.clear();
    }

    /// @brief Solves from the start point of the model.
    SqpResult solve(const NlpModel &model);

    /// @brief See SqpSolver::attach_ledger(). Numbering of the records starts again at 0.
    void attach_ledger(Ledger *ledger, std::string label_prefix);

    /// @brief See SqpSolver::attach_trace().
    /// @throws std::logic_error if a solve is running.
    void attach_trace(TraceSink *sink);

    /// @brief For the public handle, before it touches any state: marks a solve as running for as
    ///        long as the returned object lives.
    /// @throws std::logic_error if one is running: it was started out of a callback, a trace sink
    ///        or the model.
    [[nodiscard]] PublicSolveScope enter_public_solve();

    /// @brief The same refusal without the mark, for a caller that changes something before its
    ///        first solve.
    /// @throws std::logic_error if a solve is running.
    void refuse_public_solve_in_flight() const;

    /// @brief Empties what the accessors above read of the last solve, last_result() excepted, so
    ///        that a call that is refused early shows nothing of the solve before.
    void clear_call_records();

    // --- The callback for each iteration ---
    /// @brief See SqpSolver::set_iteration_callback(). During a solve the change waits: made in the
    ///        callback, until that returns; made elsewhere, such as in a trace sink, until the next
    ///        solve.
    void set_iteration_callback(IterationCallback cb,
                                IterationPayload payload = kDefaultIterationPayload,
                                CallbackScope scope = CallbackScope::kTopLevel) {
        // An empty function is the same as clear_iteration_callback(), which also resets the
        // payload and the scope.
        const IterationPayload effective = cb ? payload : kDefaultIterationPayload;
        const CallbackScope effective_scope = cb ? scope : CallbackScope::kTopLevel;
        if (callback_in_flight_ || solve_in_flight_) {
            pending_callback_ = std::move(cb);
            pending_payload_ = effective;
            pending_scope_ = effective_scope;
            // There is one place for a waiting change, also for clear_iteration_callback(): the
            // last call counts. A callback that runs for a restoration phase runs through this
            // object, so `callback_in_flight_` is set here for it too.
            pending_callback_at_entry_ = !callback_in_flight_;
            return;
        }
        // A change can still be waiting after a callback that threw. It is older than this call.
        pending_callback_.reset();
        pending_callback_at_entry_ = false;
        iteration_callback_ = std::move(cb);
        iteration_payload_ = effective;
        iteration_scope_ = effective_scope;
    }

    /// @brief The scope of the callback in force, or kTopLevel.
    CallbackScope iteration_scope() const noexcept { return iteration_scope_; }

    /// @brief The problem in whose rows an event's `lambda` is given; null: in the solver's own,
    ///        equalities first. The public handle sets it for one solve.
    void set_callback_rows(const Problem *problem) noexcept { callback_rows_ = problem; }
    /// @brief The judge of the feasible points of the running public solve, or null
    ///        (FeasiblePointScope).
    void set_feasible_point_judge(const FeasiblePointJudge *judge) noexcept { judge_ = judge; }

    /// @brief For the public handle: writes the last trace line of a solve that returns.
    void emit_solve_end(const SqpResult &result);

    /// @brief For the public handle, after an exception: if a first trace line was written and no
    ///        last one, tells the sink that the solve is over. A restoration phase does that
    ///        itself.
    void abort_trace_solve() noexcept;

    /// @brief The payload of the callback in force, or the default. A change that waits does not
    ///        show yet.
    IterationPayload iteration_payload() const noexcept { return iteration_payload_; }
    /// @brief Removes the callback and resets its payload and scope. During a solve it waits as in
    ///        set_iteration_callback().
    void clear_iteration_callback() {
        if (callback_in_flight_ || solve_in_flight_) {
            pending_callback_ = IterationCallback{};
            pending_payload_ = kDefaultIterationPayload;
            pending_scope_ = CallbackScope::kTopLevel;
            pending_callback_at_entry_ = !callback_in_flight_;
            return;
        }
        // As in set_iteration_callback().
        pending_callback_.reset();
        pending_callback_at_entry_ = false;
        iteration_callback_ = nullptr;
        iteration_payload_ = kDefaultIterationPayload;
        iteration_scope_ = CallbackScope::kTopLevel;
    }

    const SqpOptions &options() const noexcept { return opts_; }

    /// @brief For tests: the number of threads of the semismooth-Newton engine, or -1 where that
    ///        engine is not built.
    int ssn_tier_num_threads() const {
        return ssn_engine_ == nullptr ? -1 : ssn_engine_->num_threads();
    }

    /// @brief The same for the interior-point engine.
    int ipqp_tier_num_threads() const {
        return ipqp_engine_ == nullptr ? -1 : ipqp_engine_->num_threads();
    }

    /// @brief Replaces all options and all QP engines. If it throws, the solver is as it was.
    /// @throws std::invalid_argument if validate() refuses them.
    /// @throws std::logic_error if a solve is running.
    void set_options(SqpOptions o);

    /// @brief Solves from @p x0. The overloads with a model build an assembly for the call; those
    ///        below take one that the caller keeps.
    SqpResult solve(const NlpModel &model, const Vec &x0);

    /// @brief The same with limits for this call (SolveBudget).
    SqpResult solve(const NlpModel &model, const Vec &x0, SolveBudget budget);

    /// @brief Solves an assembly of the caller, which must serve no other call meanwhile.
    /// @throws std::invalid_argument also if the assembly was built for another
    ///        `common.infinite_bound`.
    SqpResult solve(NlpModelAssembly &nlp_assembly, const Vec &x0);

    /// @brief The same with limits for this call.
    SqpResult solve(NlpModelAssembly &nlp_assembly, const Vec &x0, SolveBudget budget);

    /// @brief Solves from the warm start of an earlier solve of this engine. @p warm is not
    ///        refused: what cannot be used lowers the start level, in the end to a cold start from
    ///        @p x0. Above that the start is the point of @p warm and @p x0 is ignored.
    SqpResult solve(const NlpModel &model, const Vec &x0, const detail::SqpWarmState &warm,
                    SolveBudget budget = {});

    /// @brief The same for an assembly.
    SqpResult solve(NlpModelAssembly &nlp_assembly, const Vec &x0, const detail::SqpWarmState &warm,
                    SolveBudget budget = {});

    // --- From a warm start that both engines understand ---
    //
    // It gives kSeeded at most, because it knows no matrices. Blocks of another size, another
    // declaration and values that are not finite are refused, in each qp_mode. The multipliers of
    // the bounds do not become multipliers of the solve.

    /// @brief Solves from @p warm, or from @p x0 where @p warm has no point or cannot be used.
    /// @throws std::invalid_argument if @p warm does not fit the problem (SqpSolver::solve).
    SqpResult solve(const NlpModel &model, const Vec &x0, const WarmStart &warm,
                    SolveBudget budget = {});

    /// @brief The same for an assembly.
    SqpResult solve(NlpModelAssembly &nlp_assembly, const Vec &x0, const WarmStart &warm,
                    SolveBudget budget = {});

  private:
    // Completes the result of a solve that returns, and writes its record if a ledger is attached.
    // `wall_seconds` is the time of solve_impl.
    SqpResult record_solve(SqpResult out, double wall_seconds);

    // Tests a WarmStart against the problem of this solve and turns it into this engine's own form.
    // Under QpMode::kIpqp it also keeps a start for the interior-point engine.
    detail::SqpWarmState consume_payload(const AssemblyEvalSeam &seam,
                                         const NlpModelAssembly &nlp_assembly, const Vec &x0,
                                         const WarmStart &data);

    // Puts the warm start into the result, after record_solve. If the result does not fit the
    // problem it is left out, without an exception.
    void capture_completed_warm_start(SqpResult &out, const AssemblyEvalSeam &seam,
                                      const NlpModelAssembly &nlp_assembly);

    /// @brief One solve from start to end: refuses bad arguments, writes the first trace line, runs
    ///        solve_impl_body and completes the result. A refused call writes nothing. The last
    ///        trace line of a public solve is left to the public handle.
    /// @param seam The evaluations, for the same model as @p nlp_assembly, which a restoration
    ///        phase needs to build its own problem.
    SqpResult solve_impl(AssemblyEvalSeam &seam, NlpModelAssembly &nlp_assembly, const Vec &x0,
                         const detail::SqpWarmState &warm, SolveBudget budget);

    /// @brief The iterations, and the assembly of the result. @p strategy is the step acceptance,
    ///        which the solve takes over.
    SqpResult solve_impl_body(AssemblyEvalSeam &seam, NlpModelAssembly &nlp_assembly, const Vec &x0,
                              const detail::SqpWarmState &warm, SolveBudget budget,
                              std::unique_ptr<GlobalizationStrategy> strategy);

    /// The state of one solve and its groups, defined in sqp_solver_state.h.
    struct KeptEnd;
    struct SolveState;
    struct EndCheck;
    struct RestorationState;
    struct FullStepWatchdog;
    struct BudgetBest;
    struct NonfiniteRollback;
    struct PushedRow;
    struct IterateState;
    struct SubproblemState;
    struct LimitState;
    struct RepairsTried;
    struct RecordState;
    struct GlobalizationState;
    struct AsRestorationState;

    /// @brief Fills @p st before the first iteration. In place, because the solver
    ///        points into @p st (`dual_sign_ev_`).
    void prepare_solve(SolveState &st, AssemblyEvalSeam &seam, const Vec &x0,
                       const detail::SqpWarmState &warm,
                       std::unique_ptr<GlobalizationStrategy> strategy);

    /// The state of one iteration, and what its steps hand to each other. The last two belong to a
    /// restoration phase.
    struct MajorState;
    struct PointInCallerUnits;
    struct QpAnswerRoute;
    struct ElasticReasonsWithoutProof;
    struct TrialJudgement;
    struct RestoredPointReading;
    struct RestorationPhase;

    /// @brief QpMode::kSsn: the semismooth-Newton engine solves the subproblem into `mj.qs`, or
    ///        leaves it to the active-set engine (`mj.walk_owns_this_qp`).
    void route_through_ssn_tier(SolveState &st, MajorState &mj);

    /// Counts a rejected step at this iterate, in total and by its cause.
    static void count_rejected_step(SolveState &st, detail::RejectCause cause);

    /// @brief QpMode::kIpqp: the interior-point engine solves the subproblem, or one of the engines
    ///        behind it does.
    /// @param tr_shrink_retry Whether the subproblem is the one of the last iteration, not built
    ///        anew.
    /// @param overrides For the active-set engine where that is asked instead, as in the fallback
    ///        that checks a claim of infeasibility.
    void route_through_ipqp_tier(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam, Index iter,
                                 bool tr_shrink_retry, const QpSolveOverrides &overrides);

    /// @brief Sets in @p o how accurately the next QP at the iterate has to meet its rows
    ///        (kRowAccuracyKappa): only with qp.converged_refinement, and not in a restoration
    ///        phase.
    void set_row_accuracy(const SolveState &st, QpSolveOverrides &o) const;
    /// @brief Whether the QP about to be solved counts as one that was solved since the last judged
    ///        step without a judgement of its own (asked_subproblems.h). The `asked_` members of
    ///        @p mj must be set.
    /// @param compare False: answers false.
    bool repeats_asked_subproblem(SolveState &st, const MajorState &mj, bool compare);
    /// @brief Keeps the main QP of this iteration for that comparison, unless a step has been
    ///        judged since. To be called before the iterate, the multipliers or the seed change.
    void remember_unjudged_subproblem(SolveState &st, const MajorState &mj);
    /// @brief For a step of the main QP that is not taken: takes over the multipliers and the
    ///        active set of the first-order point that the kernel engine passed on the way to it. x
    ///        stays. The caller makes the region smaller too.
    /// @return False if there is no such point, if its multipliers are not wanted or cannot be
    ///        completed to all equality rows, or if the step is the elastic ladder's. The
    ///        multipliers and the seed are then unchanged.
    bool take_left_end(SolveState &st, MajorState &mj);
    /// @brief At an optimal end: makes the row values at the iterate the last ones of the caller's
    ///        problem again, from which SolveResult::g is read.
    void put_back_row_values(const IterateState &iterate) const;
    /// @brief What the main QP of this iteration was asked with besides its data.
    detail::SubproblemKey subproblem_key(const SolveState &st, const MajorState &mj) const;
    /// @brief A least-squares estimate of the multipliers at the iterate
    ///        (polish_stationarity_multipliers), or nothing. Its factorization is counted.
    std::optional<std::pair<Vec, Vec>> estimate_prices(SolveState &st, const SqpKkt &kkt,
                                                       const AssemblyEvalSeam &seam);
    /// @brief Where the stationarity alone fails, tries that estimate, once at each x. It is taken
    ///        only if the whole test of convergence passes with it.
    /// @return Whether it was taken; the multipliers and `mj.kkt` are then the new ones.
    bool fit_standing_prices(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam);
    /// @brief The test that fails at the iterate, in words.
    std::string describe_failing_test(const SolveState &st, const MajorState &mj,
                                      const AssemblyEvalSeam &seam) const;
    /// @brief The main subproblem on the active-set engine, or on the kernel engine where that one
    ///        is used. @p offer_hot offers the factorization in @p warm, @p use_crash starts from
    ///        `crash_seed`.
    void solve_with_walk(SolveState &st, MajorState &mj, const detail::SqpWarmState &warm,
                         const QpSolveOverrides &overrides, bool offer_hot, bool use_crash);

    /// @brief The main subproblem on the kernel engine. Without a usable answer `mj.qs` is a failed
    ///        subproblem and `mj.kernel_failed` is set.
    /// @param start The active set to start from, or null.
    void solve_with_kernel(SolveState &st, MajorState &mj, const QpSolution *start);

    /// @brief Whether an optimal end is checked with second derivatives (ask_at_end): with the
    ///        kernel engine and SqpHessianMode::kExact, and not in a restoration phase.
    bool end_is_checked() const noexcept;
    /// @brief The check at an optimal end: solves the subproblem there, whose multipliers have
    ///        passed the first-order test, and looks for a way down that only negative curvature
    ///        can give.
    /// @return kGoesOn if it finds one: the step is then in `mj.qs` and is judged like any other.
    ///        Any other word ends the solve, and none takes "optimal" back.
    detail::EndWord ask_at_end(SolveState &st, MajorState &mj, const AssemblyEvalSeam &seam);
    /// @brief Keeps the end at hand in `st.end_check`. Takes `st.subproblem.qp` away, which is then
    ///        built anew: to be called before the build.
    void keep_end(SolveState &st, const MajorState &mj) const;
    /// @brief Makes a kept end the current point again. Counters and history stay.
    void put_back_end(SolveState &st, MajorState &mj, KeptEnd &&end);
    /// @brief How much the objective can change by violations within the feasibility tolerance: the
    ///        tolerance times the sum of these multipliers, in the solver's units of f.
    double feasibility_moves_f(const SolveState &st, const Vec &lambda_e, const Vec &lambda_i,
                               const Vec &z) const;

    /// @brief The subproblem at the iterate with a quasi-Newton matrix, without a call for second
    ///        derivatives. The first call makes the matrix.
    QpProblem build_qn_subproblem(SolveState &st, const SqpKkt &kkt, AssemblyEvalSeam &seam);

    /// @brief Gives the quasi-Newton matrix the pair of the step just taken, whose gradients are
    ///        both formed with the new multipliers. Nothing without such a matrix.
    void qn_offer_committed_pair(SolveState &st, const Vec &x_old, const NlpEval &ev_old);

    /// @brief How one iteration ended. The `kFinish` values end the solve and say which point and
    ///        which active set go into the result.
    enum class MajorOutcome {
        /// The next iteration follows; all state is ready for it.
        kContinue,
        /// The step was accepted and its row is pushed, but the step is not taken yet
        /// (commit_step).
        kCommitAccepted,
        /// The model has no finite values at the iterate. The result is in `st.record.out` already.
        kFinishManual,
        /// Ends at the iterate: optimal, at a limit, at a stop or stalled.
        kFinishCurrent,
        /// Ends at the best point seen (returns_best_point).
        kFinishBudgetBest,
        /// A subproblem has failed and no repair is left, or a step was refused with the radius at
        /// its floor.
        kFinishQpFailure,
        /// A restoration ended the solve after an elastic ladder without an answer. `mj.qs` is no
        /// active set for the result; the seed is used.
        kFinishRestorationSeed,
        /// A restoration ended the solve, and `mj.qs` is in the variables of this problem. Its
        /// active set is used if x has not moved.
        kFinishRestorationQp,
    };

    /// @brief How a request for a restoration ended. What it says of the end is in
    ///        SolveState::restoration.
    enum class RestorationOutcome {
        /// Refused before anything was solved.
        kRefused,
        /// The solve goes on from the restored point; its state is ready for that.
        kResumed,
        /// The solve ends, at a point of the phase or at the one before it.
        kExited,
    };

    /// @brief A start point that is offered to the restoration. Nothing here is owned.
    struct RestorationCandidate {
        /// Null: the restoration starts from the iterate.
        const Vec *x = nullptr;
        /// The evaluation at `x` without derivatives, or null if there is none. It can be moved
        /// from.
        NlpEval *values_ev = nullptr;
        /// The full evaluation at `x`, in the solver's units, for a phase that goes on over every
        /// row. It then starts at `x` without a comparison with the iterate.
        const NlpEval *continue_from = nullptr;
        /// An upper limit for the first radius of the phase, after the second-order check has led
        /// it away.
        double radius_limit = std::numeric_limits<double>::infinity();
    };

    /// @brief Looks for a point of smaller violation with a solver of its own. The caller pushes
    ///        the row of this iteration afterwards, because `mj.row` is still written here.
    /// @param all_rows For the calls that this function makes itself: a second pass, over every
    ///        equality row, after one over the retained rows.
    RestorationOutcome
    enter_restoration(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                      NlpModelAssembly &nlp_assembly, Index iter,
                      RestorationCandidate cand = {nullptr, nullptr, nullptr,
                                                   std::numeric_limits<double>::infinity()},
                      bool all_rows = false);

    /// @brief One iteration, from the residuals at its iterate to the one history row that it
    ///        pushes.
    MajorOutcome run_major(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                           NlpModelAssembly &nlp_assembly, const detail::SqpWarmState &warm,
                           const SolveBudget &budget, Index iter);

    /// The residuals of the result, from those measured where the point was evaluated. Stationarity
    /// and complementarity stay NaN if they belong to other multipliers than the returned ones.
    void set_result_residuals(SqpResult &out, const DeclaredDiagnosticsStash &declared,
                              bool bound_prices_reformed);

    /// The phase ends the solve: at its point, at the one of least violation or at the one before
    /// it.
    RestorationOutcome leave_phase_without_resume(SolveState &st, MajorState &mj,
                                                  AssemblyEvalSeam &seam,
                                                  NlpModelAssembly &nlp_assembly, Index iter,
                                                  RestorationPhase &ph);

    /// Where the phase starts: the iterate or `cand.x`. If `cand.x` is taken, its evaluation goes
    /// into `resto_ev`, in the caller's units.
    const Vec *pick_phase_start(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                const RestorationCandidate &cand, NlpEval &resto_ev);

    /// Refuses a restoration inside another one, one too many or one without iterations left.
    /// Empty: it may run.
    std::optional<RestorationOutcome> check_restoration_allowed(SolveState &st,
                                                                const MajorState &mj, Index iter,
                                                                Index spent, bool all_rows);

    /// Evaluates the start. Multipliers of a warm start that the test there refuses lower the start
    /// level to kCold.
    void evaluate_start(SolveState &st, AssemblyEvalSeam &seam, const Vec &x0, bool warm_ingest);

    /// Takes the point, the multipliers, the active set and the radius from `warm`, or the point
    /// `x0`. True for `warm`.
    bool ingest_warm_point(SolveState &st, AssemblyEvalSeam &seam, const Vec &x0,
                           const detail::SqpWarmState &warm, const Vec &warm_point);

    /// Whether `warm` comes from a subproblem of the same structure. Can cost an evaluation.
    bool warm_structure_matches(SolveState &st, AssemblyEvalSeam &seam,
                                const detail::SqpWarmState &warm, const Vec &warm_point);

    /// Finds the start level that `warm` allows and the point that it starts from, and sets the
    /// scaling of the solve there.
    void resolve_start_level(SolveState &st, AssemblyEvalSeam &seam, const Vec &x0,
                             const detail::SqpWarmState &warm, Vec &warm_point);

    /// Whether the solve may start from `warm`: the options allow it, the sizes fit and the values
    /// are finite.
    bool warm_ingest_allowed(const detail::SqpWarmState &warm, const AssemblyEvalSeam &seam) const;

    /// The result after a restoration that ends the solve.
    SqpResult end_after_restoration(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                    Index iter, MajorOutcome outcome);

    /// The result at a kept optimal end, if the solve has found no better point since. Empty if
    /// none is kept, if the solve goes on or if a later point is returned.
    std::optional<SqpResult> end_at_kept_point(SolveState &st, MajorState &mj,
                                               AssemblyEvalSeam &seam, Index iter,
                                               MajorOutcome outcome);

    /// The result at the best point seen, for kFinishBudgetBest.
    SqpResult end_at_best_point(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam, Index iter);

    /// The result for kFinishManual, at the best point seen if the options ask for that.
    SqpResult end_at_nonfinite_point(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                     Index iter);

    /// The result for kFinishQpFailure.
    SqpResult end_on_qp_failure(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam, Index iter);

    /// The result for kFinishCurrent.
    SqpResult end_at_current_point(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                   Index iter);

    /// Takes the accepted step: the radius, x, the multipliers, the quasi-Newton pair and the seed.
    void commit_step(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam);

    /// The result at a stop that came with the row of an accepted step, which is then not taken.
    /// Empty if there was none.
    std::optional<SqpResult> end_after_commit_stop(SolveState &st, MajorState &mj,
                                                   AssemblyEvalSeam &seam,
                                                   const SolveBudget &budget, Index iter);

    /// Notes for the diagnostics that the kept end is not returned.
    void record_optimum_not_returned(SolveState &st);

    /// Puts the kept end back and makes the result there.
    SqpResult finish_kept(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam, Index iter);

    /// The result at the iterate.
    SqpResult finish_here(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                          SolveStatus status);

    /// Whether a solve that ends with `status`, without an answer, returns the best point it has
    /// seen and not its last one (CommonOptions::return_best).
    bool returns_best_point(const SolveState &st, const MajorState &mj, SolveStatus status) const;

    /// Sets the bound multipliers of the result and of its warm start to 0, for an end that has
    /// done so with those of the rows.
    void clear_bound_prices(SqpResult &finished);

    /// The result at the best point seen.
    /// @param may_seed Whether the seed may go into the warm start, if that point is the iterate.
    SqpResult finish_best(SolveState &st, const MajorState &mj, AssemblyEvalSeam &seam,
                          SolveStatus status, bool may_seed = true);

    /// Throws if the iteration at which the solve ends has not pushed exactly one row, apart from
    /// that of a final attempt.
    void check_major_pushed_once(const RecordState &record, Index at_major);

    /// Judges the trial, with a second-order correction if the step is refused.
    TrialJudgement judge_step(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam, Index iter,
                              const QpAnswerRoute &route, bool zero_step, bool elastic_zero_passes);

    /// Ends the iteration after a zero step that needs no judgement; empty if it goes on.
    std::optional<MajorOutcome> end_major_if_zero_step_is_final(SolveState &st, MajorState &mj,
                                                                AssemblyEvalSeam &seam,
                                                                const QpAnswerRoute &route,
                                                                bool zero_step,
                                                                bool elastic_zero_passes);

    /// Where the answer is not optimal: its last point as a trial, the elastic ladder, or what
    /// retry_or_end_after_qp_failure does. Empty if there is a step to judge.
    std::optional<MajorOutcome> route_failed_qp_answer(SolveState &st, MajorState &mj,
                                                       AssemblyEvalSeam &seam,
                                                       NlpModelAssembly &nlp_assembly, Index iter,
                                                       const std::optional<SqpMajorRow> &row_at_xk,
                                                       QpAnswerRoute &route);

    /// Makes an answer that is called optimal but cannot be used a failed subproblem.
    QpAnswerRoute screen_qp_answer(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam);

    /// Counts the work of the subproblem, ends on a stop or the time limit, and solves once more
    /// with a larger iteration limit if the options ask for that.
    std::optional<MajorOutcome>
    count_qp_work_and_check_stop(SolveState &st, MajorState &mj, Index iter,
                                 const QpSolveOverrides &overrides,
                                 const std::optional<SqpMajorRow> &row_at_xk);

    /// Solves the subproblem with the engine of SqpOptions::qp_mode, and reports the start level
    /// used.
    void dispatch_subproblem(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                             const detail::SqpWarmState &warm, Index iter, bool tr_shrink_retry,
                             const QpSolveOverrides &overrides, bool adaptive_mu_active);

    /// Builds the subproblem if it is out of date, and checks an optimal end. Empty: an engine is
    /// to solve it, or `mj.qs` holds the step of that check already.
    std::optional<MajorOutcome> build_and_check_subproblem(SolveState &st, MajorState &mj,
                                                           AssemblyEvalSeam &seam, Index iter,
                                                           std::optional<SqpMajorRow> &row_at_xk);

    /// Evaluates the trial point, without derivatives, and fills `mj.ctx` for the judgement.
    void measure_trial(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam);

    /// Projects the step onto the variables' bounds and forms the trial point. True if x passes the
    /// test of convergence with the multipliers of a zero elastic step.
    bool place_trial_point(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                           QpAnswerRoute &route);

#ifdef HVEN_TESTING
    /// In a test build: puts the failures and steps of a test in the place of an answer.
    void forge_qp_answer_for_tests(SolveState &st, MajorState &mj, QpAnswerRoute &route);
#endif

    /// Whether the lower point of the second-order check over the carried rows lies lower over
    /// every row too. If so, `so` gets the violations over every row.
    bool violation_is_lower_over_every_row(AssemblyEvalSeam &seam, NlpModelAssembly &nlp_assembly,
                                           const RestorationPhase &ph, SqpCounters &c,
                                           detail::SecondOrderCheckResult &so);

    /// The second-order check at the point of the phase, over every row or over those that the
    /// phase carried.
    detail::SecondOrderCheckResult run_second_order_check(SolveState &st, AssemblyEvalSeam &seam,
                                                          NlpModelAssembly &nlp_assembly,
                                                          const RestorationPhase &ph,
                                                          SqpCounters &c, bool exact_hessian,
                                                          bool every_row);

    /// Decides the status, the reason and the message of a phase that ends the solve.
    void decide_restoration_status(SolveState &st, AssemblyEvalSeam &seam,
                                   NlpModelAssembly &nlp_assembly, RestorationPhase &ph);

    /// Makes the restored point the iterate, with multipliers 0, a new radius and no seed.
    RestorationOutcome resume_at_restored_point(SolveState &st, Index iter, RestorationPhase &ph,
                                                bool reduction_resume);

    /// Calls enter_restoration again, over every row.
    RestorationOutcome run_over_every_row(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                          NlpModelAssembly &nlp_assembly, Index iter,
                                          RestorationPhase &ph, bool better_than_entry);

    /// Where the phase would claim infeasibility: the second-order check, and the phase again from
    /// a lower point that it finds.
    void check_restored_point(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                              NlpModelAssembly &nlp_assembly, Index iter, RestorationPhase &ph);

    /// After the first run has stopped at a failed subproblem: the phase again, with the
    /// regularized curvature.
    void restart_regularized(SolveState &st, NlpModelAssembly &nlp_assembly, RestorationPhase &ph);

    /// Sets the options of the phase's solver, from those of this solve.
    void set_phase_options(SolveState &st, NlpModelAssembly &nlp_assembly,
                           const RestorationCandidate &cand, Index spent, RestorationPhase &ph);

    /// Ends the solve where the phase hands back a point that cannot be used.
    RestorationOutcome leave_unusable_point(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                            RestorationPhase &ph, Index iter);

    /// Makes the iterate of least violation the point of the result, if its violation is below that
    /// before the phase and below `miss`. True if so.
    bool adopt_least_point(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                           RestorationPhase &ph, double miss);

    /// Evaluates that iterate, unless it has been done.
    void measure_least_point(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                             RestorationPhase &ph);

    /// After a stop inside the phase: the point and the multipliers before the phase are the
    /// result.
    void go_back_to_entry_point(SolveState &st, MajorState &mj, const RestorationPhase &ph);

    /// The largest violation over the bounds and the rows that the phase has carried. On a scaled
    /// solve the larger of its two values in the solver's and the caller's units.
    double feasibility_over_retained_rows(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                          const RestorationPhase &ph, const Vec &lambda_e,
                                          const Vec &x, const NlpEval &ev, const SqpKkt &kkt);

    /// Evaluates the point that the last run of the phase has handed back. Costs an evaluation.
    RestoredPointReading read_phase(SolveState &st, AssemblyEvalSeam &seam,
                                    const RestorationPhase &ph);

    /// One run of the phase on `wrapper`, with at most `max_iter` iterations.
    SqpResult run_phase(SolveState &st, NlpModelAssembly &nlp_assembly, RestorationPhase &ph,
                        const RestorationModel &wrapper, int max_iter, bool stop_on_qp_failure);

    /// The largest violation of an equality row that the phase did not carry, in the caller's
    /// units.
    double largest_violation_of_dropped_rows(
        SolveState &st, AssemblyEvalSeam &seam,
        const std::optional<detail::EqualityRowSubsetModel> &resto_rows, const NlpEval &ev);

    /// What speaks against a claim of infeasibility at a restored point, without an evaluation.
    detail::InfeasibleExitFault fault_of_infeasible_claim(SolveState &st, AssemblyEvalSeam &seam,
                                                          const Vec &x, const NlpEval &ev,
                                                          const Vec &lambda_e, const Vec &lambda_i,
                                                          const Vec &z);

    /// Whether rounding of the rows could explain the violation that is left: the relative end test
    /// with second derivatives. False without a test where the solve does not use those of the
    /// model. If they cannot be evaluated, `model_unevaluated` is set instead.
    bool may_be_rounding(RecordState &record, AssemblyEvalSeam &seam,
                         NlpModelAssembly &nlp_assembly, bool &model_unevaluated, const Vec &x,
                         const NlpEval &ev, const Vec &lambda_e, const Vec &lambda_i);

    /// The relative end test (relative_end_test.h) at a restored point, with the rows in the
    /// caller's units. `W` is the Hessian of the rows, or null.
    detail::RelativeEndTest test_violation_stationarity(AssemblyEvalSeam &seam, const Vec &x,
                                                        const NlpEval &ev, const Vec &lambda_e,
                                                        const Vec &lambda_i,
                                                        const SpMatRM *W = nullptr);

    /// The largest violation at a restored point, in the solver's units and on a scaled solve also
    /// in the caller's.
    detail::FeasibilityGates feasibility_at(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                            const Vec &x, const NlpEval &ev, const SqpKkt &kkt);

    /// Writes status, reason and message of the phase's end.
    void set_restoration_exit(RestorationState &restoration, SolveStatus status, StopReason reason,
                              std::string detail = {});

    /// Adds the work of one run of the phase to the counters of this solve.
    void fold_phase(RecordState &record, const SqpResult &phase, const RestorationModel &wrapper);

    /// Writes the end of a restoration to the trace.
    void emit_restoration_exit(RestorationState &restoration, Index iter, const char *exit_s,
                               std::optional<double> violation);

    /// After a refused step: a smaller radius. Where that would be below the floor: a restoration,
    /// or the end of the solve.
    MajorOutcome shrink_or_restore_after_rejection(SolveState &st, MajorState &mj,
                                                   AssemblyEvalSeam &seam,
                                                   NlpModelAssembly &nlp_assembly, Index iter,
                                                   StepVerdict verdict,
                                                   detail::RejectCause reject_cause);

    /// Solves for a second-order correction of a refused step and judges it; `verdict` becomes an
    /// acceptance if it is good.
    void try_second_order_correction(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                     Index iter, const QpAnswerRoute &route, StepVerdict &verdict);

    /// After a subproblem without a usable answer: its last point as a trial, a retry, a
    /// restoration or the end.
    MajorOutcome retry_or_end_after_qp_failure(SolveState &st, MajorState &mj,
                                               AssemblyEvalSeam &seam,
                                               NlpModelAssembly &nlp_assembly, Index iter,
                                               QpAnswerRoute &route);

    /// What speaks for the elastic ladder after a failed subproblem although nothing proves it
    /// infeasible.
    ElasticReasonsWithoutProof elastic_reasons_without_proof(const SolveState &st,
                                                             const MajorState &mj,
                                                             const AssemblyEvalSeam &seam,
                                                             bool retryable, bool rung_left) const;
    /// Why the elastic ladder is to answer this iteration, or nothing if it is not.
    static std::optional<SqpElasticEntry> elastic_entry_reason(const MajorState &mj,
                                                               const QpAnswerRoute &route);

    /// What follows a subproblem without a usable answer.
    enum class AfterFailure {
        kRetry,   ///< The retry is prepared and the row pushed: the next iteration solves it.
        kEnd,     ///< The solve ends with this failure; the caller pushes the row.
        kRestore, ///< No retry is left: the caller asks for a restoration, then pushes the row.
    };

    /// Prepares a retry of a failed subproblem, or says what follows if none is left. `failure_s`
    /// is the name from count_qp_failure.
    AfterFailure retry_failed_subproblem(SolveState &st, MajorState &mj,
                                         const AssemblyEvalSeam &seam, Index iter,
                                         const char *failure_s, const QpAnswerRoute &route);

    /// The same after an elastic ladder without an answer.
    AfterFailure retry_or_end_after_elastic_ladder(SolveState &st, MajorState &mj,
                                                   const AssemblyEvalSeam &seam, Index iter);

    /// Solves the elastic QPs in the place of a subproblem without an answer. Empty if there is a
    /// step to judge, which is then in `mj.qs`.
    std::optional<MajorOutcome>
    answer_by_elastic_ladder(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                             NlpModelAssembly &nlp_assembly, Index iter,
                             const std::optional<SqpMajorRow> &row_at_xk, QpAnswerRoute &route,
                             SqpElasticEntry entry);

    /// Sets in `route` what speaks for the elastic ladder.
    void choose_failure_route(SolveState &st, MajorState &mj, const AssemblyEvalSeam &seam,
                              QpAnswerRoute &route);

    /// For an optimal step that the variables' bounds cut to zero: decides in `route` whether it
    /// counts as a zero step, stays as it is or makes the subproblem a failed one.
    void read_projected_zero_step(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                  QpAnswerRoute &route);

    /// Solves a subproblem once more that ended at its iteration limit, with twice the limit.
    void retry_at_iteration_limit(SolveState &st, MajorState &mj, Index iter,
                                  const QpSolveOverrides &overrides);

    /// When a subproblem comes up again: other multipliers first, then a solve for which the
    /// engines have dropped what they kept, from the same start, then the end. Empty: solve it.
    std::optional<MajorOutcome> handle_repeated_subproblem(SolveState &st, MajorState &mj,
                                                           AssemblyEvalSeam &seam);

    /// Sets the overrides of this subproblem, and in `mj` what it is asked with. True if its dual
    /// regularization follows the residual.
    bool set_qp_overrides(SolveState &st, MajorState &mj, Index iter, QpSolveOverrides &overrides);

    /// Ends the iteration if the data of the subproblem is not finite. A point that rounding has
    /// put outside its bounds is moved onto them first. Empty: the data can be used.
    std::optional<MajorOutcome> check_subproblem_data(SolveState &st, MajorState &mj,
                                                      AssemblyEvalSeam &seam, Index iter,
                                                      std::optional<SqpMajorRow> &row_at_xk);

    /// Builds the subproblem at the iterate, over the retained equality rows. `place` names the
    /// build in a report of an exception.
    void build_major_subproblem(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                detail::InnerPlace place);

    /// Builds the subproblem if it is out of date, after the equality basis. Ends the iteration if
    /// an optimal end was to be checked and the Hessian there cannot be used.
    std::optional<MajorOutcome> refresh_subproblem(SolveState &st, MajorState &mj,
                                                   AssemblyEvalSeam &seam, Index iter);

    /// Ends the iteration at a point that passes the test, at a limit or at a stop. Before that it
    /// may try other multipliers, or the point moved onto its bounds.
    std::optional<MajorOutcome> exit_at_test_or_limit(SolveState &st, MajorState &mj,
                                                      AssemblyEvalSeam &seam, Index iter,
                                                      const SolveBudget &budget);

    /// The test of convergence, on a scaled solve in the caller's units too. Sets `mj.converged`.
    void test_convergence(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam, Index iter);

    /// Keeps the iterate if it is the best so far; in a restoration phase also if it has the least
    /// violation.
    void track_best(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam);

    /// Ends the full steps after a warm start if the residuals do not fall, and goes back to the
    /// best point of them.
    void leave_full_step_mode_if_stalled(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam);

    /// Starts the step acceptance with the violation at the first iterate, and the full steps after
    /// a warm start if they are due.
    void start_globalization(SolveState &st, MajorState &mj, const detail::SqpWarmState &warm);

    /// Ends the solve at a point where a value or a derivative is not finite, and writes the result
    /// itself.
    MajorOutcome end_major_at_nonfinite_point(SolveState &st, MajorState &mj,
                                              AssemblyEvalSeam &seam, Index iter);

    /// Offers the last point of a failed subproblem as a trial. True if it was accepted.
    bool offer_failure_step(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                            QpAnswerRoute &route);

    /// Counts how the active set differs from that of the iteration before.
    void count_active_set_changes(SolveState &st, MajorState &mj);

    /// Writes the answer of the subproblem into the row of this iteration.
    void write_qp_answer_to_row(SolveState &st, MajorState &mj, const QpAnswerRoute &route);

    /// Writes a failed subproblem to the trace. Nothing if `failure_s` is null.
    void emit_qp_failure(SolveState &st, Index iter, const char *failure_s, bool ends_solve);

    /// Counts a failed subproblem by its kind and returns its name, or null if it has not failed.
    const char *count_qp_failure(RecordState &record, const MajorState &mj);

    /// Prepares the retry `rung`: what it changes, and the start of the next solve.
    void take_rung(SolveState &st, MajorState &mj, const AssemblyEvalSeam &seam, Index iter,
                   RetryRung rung);

    /// The next retry to take. Changes nothing of the solve.
    RetryRung next_rung(SolveState &st, MajorState &mj);

    /// Ends the solve at an optimal end that stands after its check.
    MajorOutcome end_major_at_optimal_end(SolveState &st, MajorState &mj, detail::EndWord word);

    /// Ends the solve at the iterate if a stop or the time limit has cut the subproblem short.
    MajorOutcome end_major_on_stopped_qp(SolveState &st, MajorState &mj, Index iter,
                                         const std::optional<SqpMajorRow> &row_at_xk, bool counted,
                                         bool time = false);

    /// The same after a solve that may have been cut short; empty if it was not. `row_at_xk` is the
    /// row of this iteration before its subproblem.
    std::optional<MajorOutcome>
    end_major_if_stopped_in_qp(SolveState &st, MajorState &mj, Index iter,
                               const std::optional<SqpMajorRow> &row_at_xk);

    /// Ends a solve that gets no further because the same subproblem comes up again.
    MajorOutcome end_major_on_repeated_subproblem(SolveState &st, MajorState &mj,
                                                  const AssemblyEvalSeam &seam);

    /// Ends the solve at the iterate after a stop, of the token or of the callback.
    MajorOutcome end_major_on_stop(SolveState &st, MajorState &mj, bool token);

    /// Notes for the kept end if the iterate is feasible and lower than it.
    void mark_lower_feasible_point(SolveState &st, MajorState &mj);

    /// Takes the last step back if the model has no finite derivatives at the new point. False if
    /// it cannot.
    bool roll_back_nonfinite_step(SolveState &st, MajorState &mj, Index iter,
                                  const std::string *cause = nullptr, bool model_failed = true);

    /// Ends an iteration that asked for a restoration. `refused` is the outcome if the solve does
    /// not go on.
    MajorOutcome end_major_after_restoration(SolveState &st, MajorState &mj,
                                             RestorationOutcome outcome, MajorOutcome refused);

    /// Ends the solve with a second row at the same point, for the attempt that ended it.
    MajorOutcome record_final_attempt(SolveState &st, MajorState &mj, MajorOutcome outcome);

    /// Drops what was kept in the coordinates of the equality rows. To be called when the rows of
    /// the QPs change.
    void drop_row_coordinate_carries(SolveState &state);

    /// The iterate in the caller's units and variables, without an evaluation.
    PointInCallerUnits caller_point(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                    bool want_diagnostics, bool want_rows = false,
                                    bool swept = false,
                                    const detail::DeclaredDiagnostics *carried = nullptr);

    /// Takes what the row and the callback's event show of the iterate. To be called again when the
    /// iterate or its multipliers change in an iteration.
    void measure_iterate(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam);

    /// Adds a row to the history and shows it to the trace and the callback. Nothing else may write
    /// to the history.
    void push_history(SolveState &st, MajorState &mj, SqpMajorRow exported);

    /// Which kind of stop has ended the solve: the token or the callback.
    static StopReason interrupt_reason(const MajorState &mj) noexcept;

    /// The message of a stopped solve; empty unless the point before a restoration has been put
    /// back.
    static std::string interrupt_detail(const RestorationState &restoration);

    /// Shows the callback the row that is pushed, from what measure_iterate has taken. Without an
    /// evaluation.
    void fire_iteration_event(SolveState &st, const SqpMajorRow &exported, const MajorState &mj,
                              const IterationRecord &record);

    /// Calls the callback. A change that it makes to itself is applied when it has returned.
    CallbackAction invoke_iteration_callback(const IterationEvent &event);

    /// Applies a change of the callback that was made while it could not be: after the callback,
    /// or, with `at_solve_entry`, at the start of the next solve.
    void apply_pending_iteration_callback(bool at_solve_entry = false);

    // Refuses an assembly built for another `infinite_bound` than that of this solve, because an
    // assembly reads its bounds once. Notes how many bounds count as absent.
    void adopt_assembly_threshold(const NlpModelAssembly &nlp_assembly);

    // The solves behind the public overloads. `outer_entry` is the time at which the call began, if
    // an overload with a model has started the clock before it built the assembly.
    SqpResult solve_from_entry(NlpModelAssembly &nlp_assembly, const Vec &x0, SolveBudget budget,
                               std::optional<std::chrono::steady_clock::time_point> outer_entry);
    SqpResult solve_from_entry(NlpModelAssembly &nlp_assembly, const Vec &x0,
                               const detail::SqpWarmState &warm, SolveBudget budget,
                               std::optional<std::chrono::steady_clock::time_point> outer_entry);
    SqpResult solve_from_entry(NlpModelAssembly &nlp_assembly, const Vec &x0, const WarmStart &warm,
                               SolveBudget budget,
                               std::optional<std::chrono::steady_clock::time_point> outer_entry);
    // What the three have in common. make_warm(seam) gives the warm start, once the evaluations can
    // be made.
    template <class MakeWarm>
    SqpResult solve_at_entry(NlpModelAssembly &nlp_assembly, const Vec &x0, SolveBudget budget,
                             std::optional<std::chrono::steady_clock::time_point> outer_entry,
                             const MakeWarm &make_warm);

    // What the overloads with a model have in common: builds the assembly and solves. `rest` is the
    // other arguments of the overload.
    template <class... Rest> SqpResult solve_on_model(const NlpModel &model, Rest &&...rest);

    // The status of a solve that ends with this failed subproblem: always kNumericalError.
    static SolveStatus map_status(QpStatus qp_status);

    /// The limits within which an inexact answer of a QP is taken (qp_inexact_acceptance.h). On a
    /// scaled solve the absolute limit of its multipliers' signs is read in the caller's units.
    detail::QpInexactBounds inexact_bounds() const noexcept {
        detail::QpInexactBounds b = detail::qp_inexact_bounds(
            opts_.qp, opts_.common.feasibility_tol, opts_.common.optimality_tol);
        if (const detail::DualSignUnits *u = dual_sign_units()) {
            b.caller_units = true;
            b.units = *u;
        }
        return b;
    }

    /// The same for an answer of main_kernel(), which is a step and no more
    /// (QpInexactBounds::step_only).
    detail::QpInexactBounds main_kernel_bounds() const noexcept {
        detail::QpInexactBounds b = inexact_bounds();
        b.step_only = true;
        return b;
    }
    /// Makes a kernel engine with the options in `opts_.qp`. hessian_known_convex is set for a
    /// damped quasi-Newton matrix, which rounding can still make indefinite
    /// (QnLiftBridge::declares_convex_hessian). With exact second derivatives the caller's word
    /// holds, but not in a restoration phase, whose Hessian is another one.
    std::shared_ptr<detail::KernelQpAdapter> make_kernel_adapter() const;
    /// The factors with which a sign of a multiplier is read in the caller's units, or null on a
    /// solve that is not scaled. They point into the evaluation of the running solve.
    const detail::DualSignUnits *dual_sign_units() const noexcept {
        if (dual_sign_seam_ == nullptr || dual_sign_ev_ == nullptr ||
            (!dual_sign_seam_->scaling().active && column_units_ == nullptr)) {
            return nullptr;
        }
        const detail::ProblemScaling &sc = dual_sign_seam_->scaling();
        dual_sign_units_.ji = &dual_sign_ev_->Ji;
        dual_sign_units_.ineq_rows = sc.active ? &sc.ineq_rows : nullptr;
        dual_sign_units_.obj = sc.active ? sc.obj : 1.0;
        dual_sign_units_.cols = column_units_;
        return &dual_sign_units_;
    }

    // Whether the solve ends where the radius would fall below its floor: at a feasible point whose
    // step promises no fall of `f` above rounding. A NaN in `pred` says no.
    bool trust_region_floor_exit(const MajorState &mj, double f, double pred) const;
    // Whether a failed subproblem ends the solve because the point is feasible, so that there is
    // nothing to restore. Not in a restoration phase.
    bool subproblem_failure_at_feasible_point(const MajorState &mj) const;
    // An infinite radius does not hit the floor; shrunk, it becomes trust_region_max.
    bool shrink_hits_floor(double delta) const {
        return std::isfinite(delta) && delta * kTrShrinkFactor < opts_.trust_region_min;
    }
    double shrunk_radius(double delta) const {
        return std::isfinite(delta) ? delta * kTrShrinkFactor : opts_.trust_region_max;
    }

    // The radius after a restoration, made from the caller's first one. The kernel engine goes on
    // with that of the phase instead (kResumedRadiusFloor). The first run of a phase starts with at
    // least this, unless RestorationCandidate::radius_limit is smaller.
    double restoration_restart_radius() const;

    // The radius after a refused step of length `step_inf` that was taken within `delta`. Only with
    // sqp.trust_region_shrink_to_step does the length count.
    double rejected_radius(double delta, double step_inf) const;
    // Half of the smaller of the two: a region that did not limit the step could give it again.
    double radius_below_step(double delta, double step_inf) const;

    // Whether rejected_radius would be below the floor.
    bool rejection_hits_floor(double delta, double step_inf) const;

    // The semismooth-Newton engine, built at its first use with the options in `opts_.qp`.
    SsnEngine &ssn_engine();

    // The options of one solve of it. `prox_sigma_init` is the proximal weight of a warm start, for
    // the first subproblem, or 0.
    SsnOptions ssn_options(double prox_sigma_init) const;

    // The interior-point engine, in the same way.
    IpqpEngine &ipqp_engine();
    // The interior-point engine of the elastic QPs. Not the one above, because those QPs have more
    // variables. Its trust region is infinite.
    IpqpEngine &elastic_ipqp_engine();

    // That engine if SqpElasticRungEngine::kTier asks for it, else null.
    IpqpEngine *elastic_rung_tier();

    // The active-set engine with the iteration limit `cap`, for a second solve after a limit. An
    // engine of its own, because the limit is fixed when one is built. Another `cap` than the last
    // one builds it anew: with a quasi-Newton lift the size of the subproblem, and so the limit,
    // can change within a solve.
    QpEngine &cap_retry_engine(Index cap);
    // The active-set engine with the other working-set algebra, for RetryRung::kAlgebra.
    QpEngine &algebra_retry_engine();

    // The options of one solve of the interior-point engine. `structure_epoch_moved` says that the
    // pattern can have changed since its last analysis: that one is then not used again.
    IpqpOptions ipqp_options(bool structure_epoch_moved) const;

    /// @brief Solves the subproblem with the semismooth-Newton engine, from the last point `ires`
    ///        of the interior-point engine.
    /// @param ssn_prox_ingested The proximal weight of a warm start; 0 afterwards.
    /// @param ssn_budget_charge Gets the factorizations, which count towards the limit of the call.
    /// @param qs The answer, if it can be used.
    /// @param qn The quasi-Newton matrix, or null.
    /// @return Whether the active-set engine has to solve the subproblem after all.
    bool route_through_ssn_warm_grade(const QpProblem &qp, const IpqpResult &ires, double delta,
                                      double &ssn_prox_ingested, Index &ssn_budget_charge,
                                      SqpCounters &counters, QpSolution &qs,
                                      const detail::EqualityBasis *eq_basis,
                                      detail::QnLiftBridge *qn);

    /// @brief The warm start of a result, without its point and multipliers.
    /// @param activity The answer whose active set belongs to the returned point, or null.
    /// @param qp_built Whether @p qp is a subproblem of this solve. If not, its structure is taken
    ///        from @p probe_ev, without a model call.
    /// @param probe_ev An evaluation of the solve at @p probe_x, or null: the warm start is then
    ///        not valid.
    /// @param dual_mu_eff The dual regularization to record, as @p primal_delta_eff is the primal
    ///        one.
    detail::SqpWarmState make_warm_start(AssemblyEvalSeam &seam, const QpSolution *activity,
                                         const QpProblem &qp, bool qp_built,
                                         const NlpEval *probe_ev, const Vec *probe_x, double delta,
                                         double dual_mu_eff, double primal_delta_eff,
                                         const GlobalizationStrategy *strategy,
                                         std::shared_ptr<const HotState> hot);

    /// On how many of the first variables a quasi-Newton matrix acts: all, or in a restoration
    /// phase the caller's.
    Index qn_probe_struct(Index n) const {
        return phase_.qn_vars >= 0 ? std::min(phase_.qn_vars, n) : n;
    }

    /// Measures the residuals of a point, without an evaluation. In a restoration phase each bound
    /// has a tolerance of its own (PhaseInputs::bound_tol).
    SqpKkt measure_kkt(const AssemblyEvalSeam &seam, const NlpEval &ev, const Vec &x,
                       const Vec &lambda_e, const Vec &lambda_i) const;
    /// @brief The limits for stationarity and complementarity at a point whose largest multiplier
    ///        is @p largest_price in the caller's units. It counts only with
    ///        sqp.relative_optimality_test, and not in a restoration phase.
    detail::OptimalityLimits optimality_limits(double largest_price) const noexcept;

    /// @brief Completes the result of a solve that ends at @p x: in the caller's units but for the
    ///        column factors, with negative inequality multipliers set to 0. On a solve with scaled
    ///        rows or objective it evaluates the point once more without the factors, where the
    ///        model can.
    /// @param kkt The residuals at @p x, whose bound multipliers are exported.
    /// @param stash The measures of @p x in the units of the solve. Where the point is evaluated
    ///        again, only whether its multipliers had been replaced is read.
    /// @param multipliers_are_caller_scale Whether the multipliers are those of a restoration
    ///        phase, which are in the caller's units already.
    SqpResult finish(const SolveState &st, AssemblyEvalSeam &seam, SqpResult out,
                     SolveStatus status, const Vec &x, const Vec &lambda_e, const Vec &lambda_i,
                     const SqpKkt &kkt, double f, detail::SqpWarmState warm,
                     const DeclaredDiagnosticsStash &stash,
                     bool multipliers_are_caller_scale = false);

    /// @brief Computes the factors of objective and rows at @p x0 and gives them to @p seam, which
    ///        must have none. Nothing if neither the options nor the column scaling ask for that.
    /// @return How many evaluations it cost, 0 or 1. The caller counts them.
    Index install_solve_scaling(AssemblyEvalSeam &seam, const Vec &x0) const;

    /// @brief Chooses column factors and runs solve_impl in the scaled variables, or as it is where
    ///        there are none. Factors of a usable warm start are taken over; else the Jacobians are
    ///        evaluated at up to two points. The factors go into the exported warm start.
    SqpResult solve_column_scaled(AssemblyEvalSeam &seam, NlpModelAssembly &nlp_assembly,
                                  const Vec &x0, const detail::SqpWarmState &warm,
                                  SolveBudget budget);

    /// The largest column factor allowed: each setting has an option of its own.
    double column_factor_limit() const noexcept {
        return opts_.column_scaling == SqpColumnScaling::kAlways ? opts_.column_scaling_factor_max
                                                                 : opts_.scaling_factor_max;
    }

    /// @brief Brings the answer of a column-scaled solve into the caller's variables and measures
    ///        it there, with one evaluation if the model can give one. The exported warm start too.
    void map_column_scaled_answer(SqpResult &out);
    /// Does that once for a solve with column factors, and then confirm_status_in_caller_units. If
    /// the model throws, what the solve has reached is kept.
    void finish_columns(SqpResult &out);
    /// On a scaled solve: takes "optimal" or "acceptable" back if the residuals in the caller's
    /// units are outside its tolerances.
    void confirm_status_in_caller_units(SqpResult &out);
    /// @brief Sets SolveResult::infeasibility_certified: whether the constraints linearized at the
    ///        returned point are proved to have no solution within the bounds, with weights made
    ///        from the returned multipliers (linearized_infeasibility.h). Without an evaluation.
    ///        Uses up the rows that `finish_record_` has kept.
    /// @param caller_seam For the bounds, in the caller's variables.
    void prove_returned_infeasibility(const AssemblyEvalSeam &caller_seam, SqpResult &out);
    /// Whether a point can be called acceptable in the caller's units. On a scaled solve it costs
    /// an evaluation; if that fails, the answer is no. The multipliers are in the solver's units.
    /// Without scaling always true.
    bool acceptable_in_caller_units(AssemblyEvalSeam &seam, SqpResult &out, const Vec &x,
                                    const Vec &lambda_e, const Vec &lambda_i,
                                    bool multipliers_are_caller_scale);

    SqpOptions opts_;
    // What `opts_.experimental` says, read anew by set_options().
    SqpExperimental experimental_;
    // Whether the kernel engine solves the subproblems: chosen at the start of each solve.
    bool kernel_selected_ = false;
    // What solve_column_scaled tells the solve that it runs; without column factors, and between
    // solves, as declared here. `column_units_` is d in x = d x~. `column_caller_seam_` evaluates
    // the caller's model. `force_row_scaling_`: rows and objective are scaled too, as
    // SqpColumnScaling::kAuto does. `column_probe_evals_` is the evaluations spent on the choice,
    // which solve_impl counts.
    const Vec *column_units_ = nullptr;
    AssemblyEvalSeam *column_caller_seam_ = nullptr;
    // For dual_sign_units(): set while solve_impl_body runs.
    const AssemblyEvalSeam *dual_sign_seam_ = nullptr;
    const NlpEval *dual_sign_ev_ = nullptr;
    mutable detail::DualSignUnits dual_sign_units_;
    bool force_row_scaling_ = false;
    Index column_probe_evals_ = 0;
    // The report of the choice, which solve_impl writes into the result if `column_report_set_`.
    bool column_report_set_ = false;
    double column_report_spread_ = 1.0;
    double column_report_min_ = 1.0;
    double column_report_max_ = 1.0;
    // Tells whether the running public solve has seen a feasible point; or null. If it has, the
    // solve does not say "infeasible". Null in a restoration phase.
    const FeasiblePointJudge *judge_ = nullptr;
    bool feasible_point_held() const noexcept;
    // The radius that finish() has last put into a warm start. The solve around a restoration phase
    // reads it.
    double finished_radius_ = 0.0;
    // Whether the answer is in the caller's variables already. Reset by each solve.
    bool columns_finished_ = false;
    // What the model could not give at the returned point, so that a scaled solve does not ask for
    // it again. Reset by each solve.
    struct MissingValues {
        // The rows, their Jacobians or the gradient of the Lagrangian: then the point is not
        // evaluated again.
        bool constraints = false;
        bool f = false;
        bool gradient = false;
        bool any() const { return constraints || f || gradient; }
        // Whether the point can be evaluated again. An end that rests on the rows needs no
        // objective.
        bool measurable(bool rests_on_rows) const {
            return !any() || (rests_on_rows && !constraints);
        }
    };
    MissingValues missing_at_return_;
    // On a scaled solve: the end as it was before "acceptable", for the case that the last
    // measurement does not support that.
    struct ExitBeforeLabel {
        SolveStatus status = SolveStatus::kNumericalError;
        StopReason reason = StopReason::kNone;
        std::string detail;
        std::optional<IterationSnapshot> best_iterate;
    };
    // See last_proved_distance().
    std::string proved_distance_;
    // What finish() leaves for the steps after it. Reset by each solve.
    struct FinishRecord {
        // Whether the exported z is that of the feasibility problem of a restoration.
        bool exported_feasibility_price = false;
        // Whether z was set to 0 with the multipliers of the rows. It is then not measured again.
        bool cleared_prices = false;
        // Whether the returned multipliers meet the absolute limits too, where the test was the
        // relative one.
        bool absolute_at_cut = true;
        std::optional<ExitBeforeLabel> before_label;
        // On a scaled solve: the best point, which an optimal result does not report, in case the
        // last measurement fails.
        std::optional<IterationSnapshot> withheld_best;
        // The caller's rows at the returned point, if the solve ends as infeasible, for
        // prove_returned_infeasibility.
        std::optional<detail::LinearizedRows> returned_rows;
    };
    FinishRecord finish_record_;
    // The active-set engine. One for all iterations, because each subproblem starts from what the
    // last one has left; so a solver cannot be used from two threads at once. A pointer, because
    // set_options() replaces it. Never null.
    std::unique_ptr<QpEngine> engine_;
    // The next four are built at their first use, because each holds a factorization, and dropped
    // by set_options(). What they are for stands at the functions that build them.
    std::unique_ptr<SsnEngine> ssn_engine_;
    std::unique_ptr<IpqpEngine> ipqp_engine_;
    std::unique_ptr<IpqpEngine> elastic_ipqp_engine_;
    std::unique_ptr<QpEngine> cap_retry_engine_;
    // The kernel engine of the main subproblems and the corrections, built and dropped in the same
    // way. Shared with nobody.
    std::shared_ptr<detail::KernelQpAdapter> kernel_engine_;
    MainKernelCounts kernel_counts_; // of the last solve; cleared by the next
    // The kernel engine of the elastic QPs. A second one, because each keeps what it knows of its
    // own shape of problem.
    std::shared_ptr<detail::KernelQpAdapter> kernel_rung_engine_;
    ElasticKernelCounts elastic_kernel_counts_;                         // the same
    SideKernelCounts correction_kernel_counts_;                         // the same
    std::vector<RestorationRunKernelCounts> restoration_kernel_counts_; // the same
    /// Keeps the counts of one run of a restoration phase.
    void keep_kernel_counts(const SqpSolverImpl &phase) {
        restoration_kernel_counts_.push_back({phase.kernel_counts_, phase.elastic_kernel_counts_,
                                              phase.correction_kernel_counts_,
                                              phase.phase_.stop_on_qp_failure});
    }
    /// `kernel_engine_`, built if it is not there yet.
    KernelQpAdapter &main_kernel();
    /// Solves the correction `soc_qp` into `mj.qs_soc` and checks the answer. True if the kernel
    /// engine solved it. `soc_overrides` is for the active-set engine.
    bool solve_correction(SolveState &st, MajorState &mj, const QpProblem &soc_qp,
                          const QpSolution &seed_soc, const QpSolveOverrides &soc_overrides,
                          Index iter);
    /// The same on the kernel engine, from the step `start_x` with the active set of `seed`.
    QpSolution solve_correction_on_kernel(SolveState &st, const QpProblem &qp,
                                          const QpSolution &seed, const Vec &start_x);
    /// Whether this solve uses the kernel engine, for elastic QPs, corrections and restorations
    /// too.
    bool kernel_alone() const noexcept { return kernel_selected_; }
    /// The kernel engine for the elastic QPs, or nothing if this solve does not use it.
    std::optional<ElasticRungKernel> elastic_rung_kernel(const LimitState &limits);
    // Where the elastic ladder counts its stops by the multipliers, or null: no such stops.
    ElasticStopCounts *elastic_stop() noexcept {
        return kernel_alone() ? &elastic_stop_counts_ : nullptr;
    }
    ElasticStopCounts elastic_stop_counts_; // of the last solve; cleared by the next
    void fold_elastic_stop_counts(const SqpSolverImpl &phase) noexcept {
        elastic_stop_counts_.asked += phase.elastic_stop_counts_.asked;
        elastic_stop_counts_.exact += phase.elastic_stop_counts_.exact;
        elastic_stop_counts_.stops += phase.elastic_stop_counts_.stops;
    }
    // The iteration limit that `cap_retry_engine_` was built with.
    Index cap_retry_engine_cap_ = 0;
    // Built at its first use, as the engines above.
    std::unique_ptr<QpEngine> algebra_retry_engine_;

    // The console of this solve, and the sink that joins it with the caller's. Made anew by each
    // solve, null where they are not needed. A restoration phase has no console.
    std::unique_ptr<ConsoleTraceSink> console_;
    std::unique_ptr<FanOutTraceSink> fanout_;
    // The sink that the caller has attached.
    TraceSink *user_trace_ = nullptr;
    // The sink that a solve writes to: the caller's, the console or both. Between solves the
    // caller's or that of the last solve. Every trace line goes here, in spite of the name.
    TraceSink *ipqp_trace_ = nullptr;
    /// A public solve has written its first trace line and not yet its last.
    bool trace_solve_open_ = false;

    // These write one line each, if there is a sink.
    void emit_trace_route(const IpqpRouteTraceEvent &event) const;
    void emit_trace_fallback_verdict(const SqpFallbackVerdictTraceEvent &event) const;
    /// The line of one iteration, from the record that `history` keeps.
    void emit_trace_iter(const IterationRecord &record) const;
    /// Writes a message. `build` returns it and is only called if there is a sink.
    template <class Build> void emit_message(Build &&build) const;
    /// A message that has nothing but its kind and the iteration.
    void emit_note(MessageKind kind, Index iter) const;
    /// publish_stop, and a message if a stop of the callback or the token has ended a public solve.
    void publish_stop_at(Index iter, StopReason reason, std::string detail);
    /// The sizes of the problem for the first trace line; in a restoration phase those of the
    /// caller's problem.
    ProblemStatistics trace_statistics_;
    // The start of the next solve of the interior-point engine, or nothing. It comes from a warm
    // start, or after a claim of infeasibility that was wrong from the answer that showed it. Used
    // once.
    std::optional<IpqpSeed> ipqp_staged_seed_;
    // The largest proximal weight of the semismooth-Newton solves of this solve, for the exported
    // warm start. Reset by each solve.
    double ssn_prox_sigma_out_ = 0.0;
    // The largest one among the solves with a usable answer, and the point of that solve.
    double ssn_prox_center_sigma_out_ = 0.0;
    Vec ssn_prox_center_x_out_, ssn_prox_center_lambda_out_;
    // Writes the best point into the result, if one was kept and the status is neither kOptimal nor
    // kAcceptable.
    void attach_best_iterate(const RecordState &record, SolveStatus status, SqpResult &out) const;
    // Failed extensions of a proximal centre to all equality rows, until solve_impl_body counts
    // them.
    Index eq_prox_lift_failures_ = 0;
    // False in the solver of a restoration phase, which therefore starts no other one.
    bool allow_restoration_ = true;

    // True in that solver and in no other.
    bool is_restoration_sub_driver_ = false;
    // How many declared bounds this solve reads as absent.
    Index solve_absent_bounds_ = 0;

    // How the last solve ended. Each solve clears these, but for `last_result_`.
    StopReason last_stop_reason_ = StopReason::kNone;
    /// Whether the status rests on the rows alone, so that the returned point needs no objective.
    bool rests_on_rows(SolveStatus status) const {
        return status == SolveStatus::kInfeasible ||
               last_stop_reason_ == StopReason::kRestorationSecondOrderRefuted;
    }
    std::string stop_detail_;
    std::string unmeasured_reason_;
    detail::InnerFailures inner_failures_;
    SqpResult interrupted_result_;
    bool interrupted_ready_ = false;
    SqpResult last_result_;
    // Sets why the solve ends. The last call counts.
    void publish_stop(StopReason reason, std::string detail) {
        last_stop_reason_ = reason;
        stop_detail_ = std::move(detail);
    }
    // Whether the iterate is still the start point.
    bool at_start_point(const SolveState &st) const;
    // What is not finite at the iterate, or what the model said when it threw, and where.
    std::string describe_nonfinite_point(const SolveState &st, Index iter) const;
    /// @brief For an iterate where only the Hessian is not finite: whether it passes the test of
    ///        convergence with multipliers estimated without second derivatives. If so, they and
    ///        their residuals are written.
    bool hessian_free_certificate(SolveState &st, const MajorState &mj, AssemblyEvalSeam &seam,
                                  Vec &lambda_e, Vec &lambda_i, SqpKkt &kkt);
    /// @brief Whether stationarity, feasibility in the solver's units, complementarity and the
    ///        signs of the multipliers are within their limits.
    bool convergence_conjuncts(const SqpKkt &k, const detail::FeasibilityGates &gates) const;
    /// @brief Whether a restoration phase that has converged may end at its iterate: yes if the
    ///        caller's rows are met, if the relative end test passes, or after
    ///        kRelativeEndTestRefusals refusals without a fall of the violation. Counts the
    ///        refusals in @p st.
    bool phase_may_end_here(SolveState &st, const AssemblyEvalSeam &seam) const;
    /// @brief The caller's rows at an iterate of a restoration phase, without the slacks.
    void restoration_wrapper_original_rows(const IterateState &iterate, Vec &ce, Vec &ci) const;
    /// @brief The test of convergence for a point, its evaluation and these multipliers, in both
    ///        units on a scaled solve. Without an evaluation or a factorization.
    detail::TestReading read_test(const SolveState &st, const AssemblyEvalSeam &seam,
                                  const NlpEval &ev, const Vec &x, const SqpKkt &k,
                                  const Vec &lambda_e, const Vec &lambda_i) const;
    /// @brief The same at the iterate with the multipliers of @p qs, as if its step were zero.
    detail::TestReading test_answer(const SolveState &st, const AssemblyEvalSeam &seam,
                                    const QpSolution &qs) const;
    /// @brief Whether the end of the step of @p qs, projected onto the bounds, passes the test with
    ///        its multipliers. Costs an evaluation. False for a zero step.
    bool projected_step_passes(SolveState &st, AssemblyEvalSeam &seam, const QpSolution &qs);
    /// @brief Where only the products of bound multipliers and distances keep the iterate from
    ///        passing the test: moves those variables onto their bounds and evaluates there. The
    ///        point is taken if it passes, unless the objective and the violation are both worse
    ///        there. Tried once for a point and its multipliers.
    /// @return Whether it was taken.
    bool try_move_onto_bounds(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam);
    /// @brief Whether this solve is scaled, in rows, objective or columns.
    bool caller_units_differ(const SolveState &st) const;
    /// @brief Whether stationarity and complementarity are within @p tol in the caller's units. For
    ///        a scaled solve. Without an evaluation.
    detail::CallerOptimalVerdict
    caller_optimal_verdict(const SolveState &st, const AssemblyEvalSeam &seam, const NlpEval &ev,
                           const Vec &x, const SqpKkt &k, const Vec &lambda_e, const Vec &lambda_i,
                           const detail::OptimalityLimits &tol) const;
    // The subproblem with the model's Hessian. An EvaluationError from that leaves the function
    // only at the start point of a public solve, and not if `at_an_end`; otherwise the Hessian is
    // NaN.
    QpProblem build_exact_subproblem(SolveState &st, AssemblyEvalSeam &seam, bool at_an_end);
    // Narrows the bounds of the subproblem by SqpOptions::caller_step_limit, and notes where.
    void limit_subproblem_step(SolveState &st) const;
    // Keeps what a solve has reached when an exception leaves it, for take_interrupted_result().
    void record_interrupted_solve(SolveState &st, const AssemblyEvalSeam &seam) noexcept;
    // The same for an exception after that, while a column-scaled answer is measured. The vectors
    // of `out` are in the caller's variables already.
    void keep_interrupted_answer(SqpResult out) noexcept;
    // After a last measurement in which something failed: a status that rests on it becomes
    // kNumericalError, and "acceptable" is taken back. Any other status stays, and so does the
    // point.
    void settle_verdict(SqpResult &out, bool verdict_measured, const std::string &why);

    // For the names of the files that QPs are written to.
    std::uint64_t dump_solver_id_ = detail::next_qp_dump_solver_id();
    // How many runs of restoration phases this object has made, for their names in the ledger.
    Index restoration_phase_runs_ = 0;
    // Judges the trial `x` with its values `ev`. In a phase that is judged by the violation, the
    // slacks are first set to what the rows leave, and an accepted `x` and `ev` are those of that
    // point.
    StepVerdict judge_trial(SolveState &st, AssemblyEvalSeam &seam, StepContext &ctx, Vec &x,
                            NlpEval &ev);
    // Of all iterates of a restoration, over all runs of its phase, the one whose largest violation
    // is the least, counted over every row of the caller. Only this one is kept, so another
    // feasible one, with a finite objective, can be lost. Held by RestorationState.
    struct LeastPoint {
        double miss = std::numeric_limits<double>::infinity();
        Vec x, lambda_e, lambda_i, z;
    };
    // What a restoration phase sets in its solver before a run. In any other solver as declared
    // here.
    struct PhaseInputs {
        // The distance below which a bound counts as active in the residuals, for each variable.
        // Empty: feasibility_tol.
        Vec bound_tol;
        // How many of the first variables have curvature under a quasi-Newton matrix, or -1 for
        // all. The slacks have none.
        Index qn_vars = -1;
        // How many of the first variables SqpOptions::caller_step_limit counts for, and their
        // column factors, or null.
        Index step_limit_block = -1;
        const Vec *step_limit_factors = nullptr;
        // The column factors of the solve around the phase, or null, for the relative end test.
        const Vec *column_units = nullptr;
        // With SqpRestorationCurvature::kModelThenRegularized: the run ends at its first failed
        // subproblem, for a restart with the regularized curvature.
        bool stop_on_qp_failure = false;
        // The problem of the phase, from which the violation of the caller's rows is read.
        const RestorationModel *wrapper = nullptr;
        // Where the run notes an iterate of smaller violation.
        LeastPoint *least_point = nullptr;
        // The equality rows that the phase carries, or null for all.
        const detail::EqualityRowSubsetModel *rows = nullptr;
        // Whether the steps are judged by the violation (restoration.h, WHICH JUDGE A RESTORATION
        // PHASE HAS).
        bool by_violation = false;
        // The stall test that the runs of a phase share, or null, and the work that the phase had
        // done before this run. The run sets `stall_fired` if that test has ended it: its
        // kWorkLimit is then no limit of the caller's.
        RestorationStallWindow *stall = nullptr;
        Index stall_offset = 0;
        bool stall_fired = false;
    };
    PhaseInputs phase_;

    // True while solve_impl runs on this object.
    bool solve_in_flight_ = false;

    // True from the call of a public solve until it returns (solve_in_flight.h).
    bool public_solve_in_flight_ = false;

    // Null: no ledger. See attach_ledger.
    Ledger *ledger_ = nullptr;
    std::string label_prefix_;
    Index solve_counter_ = 0;

    // The warm start of the last solve that returned, if `solve_completed_`.
    WarmStart completed_warm_;
    // A solve has returned, with whatever status, and its warm start could be made.
    bool solve_completed_ = false;
    // 1 if the warm start of this call had a polish block that was not used, because it had no
    // point; else 0. Set before solve_impl, which writes it into the result.
    Index payload_polish_ignored_ = 0;

    // The callback of the caller; empty: none. The solver of a restoration phase gets one that
    // passes its events on to this one.
    IterationCallback iteration_callback_;

    // What it wants to see, which is all that is prepared for it.
    IterationPayload iteration_payload_ = kDefaultIterationPayload;
    // Whether it is called in a restoration phase too.
    CallbackScope iteration_scope_ = CallbackScope::kTopLevel;
    // The problem in whose rows an event's `lambda` is given, or null: in the solver's own,
    // equalities first.
    const Problem *callback_rows_ = nullptr;
    // For the events, so that their vectors are not allocated each time.
    Vec event_lambda_scratch_;
    Vec event_g_scratch_;
    Vec event_violation_scratch_;

    // True while the callback runs. A change of it then waits in `pending_callback_`; an empty
    // function there means "remove it".
    bool callback_in_flight_ = false;
    std::optional<IterationCallback> pending_callback_;
    // The payload and the scope that wait with it.
    IterationPayload pending_payload_ = kDefaultIterationPayload;
    CallbackScope pending_scope_ = CallbackScope::kTopLevel;
    // The solver of the restoration phase that is running, or null. Not owned. For
    // push_payload_to_restoration_sub().
    SqpSolverImpl *restoration_sub_ = nullptr;
    // Gives `iteration_payload_` to that solver.
    void push_payload_to_restoration_sub();
    // The waiting change was made outside the callback: it is applied at the next solve, not after
    // the callback.
    bool pending_callback_at_entry_ = false;

    // When the running call began, for IterationEvent::elapsed_seconds.
    std::chrono::steady_clock::time_point entry_time_{};

    /// The events of this solve so far, those of restoration phases included.
    Index event_count_ = 0;

    // The flag of a stop request while a solve runs, or null.
    const std::atomic<bool> *qp_stop_ = nullptr;
    // Gives the flag, or null, to the active-set engines and the others that exist. Not to
    // `cap_retry_engine_`; the kernel engine gets the flag with a request.
    void arm_qp_stop(const std::atomic<bool> *flag) noexcept;

    friend struct SqpSolverAccess;
};

/// For tests: reaches what a public SqpSolver does not show.
struct SqpSolverAccess {
    static SqpSolverImpl &impl(SqpSolver &solver) { return solver.impl(); }
    static const SqpSolverImpl &impl(const SqpSolver &solver) { return solver.impl(); }
    /// Whether the kernel engine of the elastic QPs exists and keeps the active set of an earlier
    /// one.
    static bool rung_kernel_keeps_labels(const SqpSolver &solver);
    /// Whether the engine of cap_retry_engine() exists and keeps something of an earlier QP.
    static bool cap_retry_keeps_state(const SqpSolver &solver) {
        const auto &e = solver.impl().cap_retry_engine_;
        return e != nullptr && e->hot_state() != nullptr;
    }
    /// The same for algebra_retry_engine().
    static bool algebra_retry_keeps_state(const SqpSolver &solver) {
        const auto &e = solver.impl().algebra_retry_engine_;
        return e != nullptr && e->hot_state() != nullptr;
    }
    /// Whether the solver and its engines have given the stop flag back. The kernel engines keep
    /// none.
    static bool qp_stop_disarmed(const SqpSolver &solver) {
        const SqpSolverImpl &d = solver.impl();
        const auto off = [](const auto &e) { return e == nullptr || e->stop_flag() == nullptr; };
        return d.qp_stop_ == nullptr && off(d.engine_) && off(d.ssn_engine_) &&
               off(d.ipqp_engine_) && off(d.elastic_ipqp_engine_) && off(d.cap_retry_engine_) &&
               off(d.algebra_retry_engine_);
    }
    /// The number of threads of the active-set engine.
    static int walk_tier_threads(const SqpSolver &solver) {
        return solver.impl().engine_->num_threads();
    }
    /// That of the semismooth-Newton engine, or -1 if it is not built.
    static int ssn_tier_threads(const SqpSolver &solver) {
        return solver.impl().ssn_tier_num_threads();
    }
    /// That of the interior-point engine, or -1 if it is not built.
    static int ipqp_tier_threads(const SqpSolver &solver) {
        return solver.impl().ipqp_tier_num_threads();
    }
    /// The options that SqpSolverImpl::ssn_options gives, without a solve.
    static SsnOptions ssn_options(const SqpSolver &solver, double prox_sigma_init) {
        return solver.impl().ssn_options(prox_sigma_init);
    }
};

} // namespace hven::detail
