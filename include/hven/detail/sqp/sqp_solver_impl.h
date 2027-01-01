// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#pragma once

/// @file
/// @brief The SQP major loop: a trust-region globalization over nlp_model.h's
///        NLP, with an elastic reformulation for infeasible subproblems, one
///        second-order correction per rejected trial, and a restoration phase.
/// @see docs/notes/2026-09-header-prose-archive.md §sqp_solver.h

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

/// @brief Forward-declared, not included: only
/// two `unique_ptr` members name these types here, and including
/// `trace/console_trace_sink.h` pulled `fmt/color.h` and both sink classes
/// into EVERY consumer of this header -- FORTY-NINE translation units in this
/// tree, all but a handful of which never name a console. The interior-point solver's header
/// already forward-declares them for the same reason. A `unique_ptr` member of an incomplete type
/// needs the owner's destructor (and any `reset()`) where the type is complete, which is why
/// `~SqpSolver` is declared below and DEFINED in src/sqp/driver/sqp_solver.cpp; both sink classes
/// are non-copyable and non-movable, so nothing else in this header instantiates their deleters.
class EqualityBasis;
struct SecondOrderCheckResult;

/// @brief Evaluates the model once at `x`: f, grad f, cE, cI, Je and Ji.
/// @param model The problem.
/// @param x     The point; must have size model.n().
/// @return The five quantities at `x`. Empty constraint blocks are skipped, so
///         the per-call count is exactly 2 + 2*[me>0] + 2*[mi>0].
/// @throws std::invalid_argument if `x` is mis-sized or any callback return's
///         shape contradicts the model's declared dimensions.
NlpEval eval_nlp(const NlpModel &model, const Vec &x);

/// @brief Evaluates f, cE and cI at `x` only -- no derivatives.
/// @param model The problem.
/// @param x     The point; must have size model.n().
/// @return An NlpEval whose grad/Je/Ji are correctly sized ZEROS -- n, me x n
///         and mi x n -- rather than empty, and whose `all_finite` covers
///         f/cE/cI only. Use it only where the derivatives go unread.
/// @throws std::invalid_argument if `x` is mis-sized, or if eval_values
///         returns a cE or cI whose size contradicts model.me()/model.mi().
NlpEval eval_nlp_values(const NlpModel &model, const Vec &x);

/// @brief Fills in the derivatives an eval_nlp_values() bundle is missing,
///        leaving its f/cE/cI untouched.
/// @param model The problem.
/// @param x     The point `ev` was taken at.
/// @param ev    The bundle to complete, in place.
/// @throws std::invalid_argument if eval_grad returns a size other than
///         model.n(), or eval_jac_e/eval_jac_i return a matrix whose shape
///         contradicts model.me()/model.mi() x model.n().
void upgrade_to_full(const NlpModel &model, const Vec &x, NlpEval &ev);

/// @brief The globalization violation measure h(x): the l1 norm of the
///        equality residuals plus the positive parts of the inequality rows.
/// @param ev An evaluation at the point of interest; bounds are NOT included.
/// @return h >= 0, or NaN if any constraint value is NaN -- non-finite values
///         propagate deliberately rather than being swallowed here.
double constraint_violation_l1(const NlpEval &ev);

/// @brief The same measure of the rows linearized at the point of @p ev: ||cE + Je p||_1 plus the
///        positive parts of cI + Ji p, over every row of the model, whatever rows a QP carries.
/// @param sc Row scales of the solve, to read the sum in the caller's units. Only a record passes
///           them; a decision reads the units of the solve.
/// @return Null when @p p is not finite or not of the size of the gradient. An infinite entry
///         would else read as an infinite violation, which no step in the radius could lower.
std::optional<double> linearized_violation_all_rows(const NlpEval &ev, const Vec &p,
                                                    const ProblemScaling &sc = {});

/// @brief The box half of the violation: sum_i max(0, l_i - x_i) + max(0, x_i - u_i).
///
/// Read beside constraint_violation_l1 wherever h DECIDES the ladder -- as its own
/// conjunct in the sufficient-reduction resume, added to it in the dependency-blocker
/// termination's elastic guard (the restoration resume test reads `SqpKkt::feasibility`) -- and
/// nowhere else: the funnel's iterates are x + p with p inside the QP's own box, so there
/// the term is zero up to the rounding of x + (l - x), which it must not turn
/// into a trajectory. 0 on an in-box point; NaN if x is NaN.
/// @throws std::invalid_argument if the three sizes differ.
double box_violation_l1(const Vec &x, const Vec &lo, const Vec &up);

/// @brief What a point may miss and still be called optimal.
struct OptimalityLimits {
    /// @brief For a stationarity component and, on the solve's way, a wrong-signed price.
    double stationarity = 0.0;
    /// @brief For a price times its distance.
    double complementarity = 0.0;

    OptimalityLimits(double both = 0.0) noexcept : stationarity(both), complementarity(both) {}
};

/// @brief How far the relative test of an optimal point can go (sqp.relative_optimality_test):
///        whatever the multipliers, a stationarity component above 1 and a price times distance
///        above 1e-4 are refused, both in the caller's units. IPOPT holds its scaled test to the
///        same two numbers (its options dual_inf_tol and compl_inf_tol).
inline constexpr double kRelativeStationarityCeiling = 1.0;
inline constexpr double kRelativeComplementarityCeiling = 1e-4;

/// @brief THE RELATIVE TEST'S LIMITS: @p tol times max(1, @p largest_price), at most the two
///        ceilings and at least @p tol. @p tol itself where the price is not finite.
inline OptimalityLimits relative_optimality_limits(double tol, double largest_price) noexcept {
    OptimalityLimits limits(tol);
    if (std::isfinite(largest_price)) {
        const double scaled = tol * std::max(1.0, largest_price);
        limits.stationarity = std::max(tol, std::min(scaled, kRelativeStationarityCeiling));
        limits.complementarity = std::max(tol, std::min(scaled, kRelativeComplementarityCeiling));
    }
    return limits;
}

/// @brief The KKT measurement of one NLP iterate.
struct SqpKkt {
    /// @brief inf-norm stationarity residual.
    double stationarity = 0.0;
    /// @brief inf-norm constraint violation, bounds included.
    double feasibility = 0.0;
    /// @brief inf-norm complementarity residual, the larger of the two parts below.
    double complementarity = 0.0;
    /// @brief The inequality rows' part: max_j |lambda_i(j)| max(0, -cI_j).
    double row_complementarity = 0.0;
    /// @brief The variable bounds' part: the largest bound_price_product over the variables, at
    ///        the activity tolerance of the measurement.
    double bound_complementarity = 0.0;
    /// @brief bound_price_product per variable.
    Vec bound_products;
    /// @brief The worst wrong-signed inequality price in the
    ///        stationarity measure's units, max_j max(0, -lambda_i(j)) max(1, ||grad cI_j||inf);
    ///        0 when every lambda_i >= 0. The convergence test and the acceptable tier read it
    ///        (dual_sign_within). Bound prices are model-implied and signed inside `stationarity`.
    double dual_sign = 0.0;
    /// @brief grad f + Je^T lambda_e + Ji^T lambda_i (bound term NOT subtracted).
    Vec grad_lag;
    /// @brief Model-implied bound multipliers: grad_lag at an active bound, else 0.
    Vec z;

    /// @brief False if x, anything the model returned at x, or the resulting
    ///        grad_lag is NaN or infinite. A caller must branch on this before
    ///        reading the residuals as numbers.
    bool finite = true;

    /// @brief The scalar the contraction test reads; the convergence test reads it
    ///        and, separately, `complementarity`.
    /// @return max(stationarity, feasibility); NaN when `finite` is false.
    double residual() const { return std::max(stationarity, feasibility); }

    /// @brief What the test of an optimal point asks at these multipliers, set by measure_kkt:
    ///        common.optimality_tol, or more with sqp.relative_optimality_test.
    OptimalityLimits limits;
};

/// @brief The price of one variable's bound times the variable's distance from the side that
///        price pays for: max(0, g) max(0, x - lo) where the lower side is active and
///        max(0, -g) max(0, up - x) where the upper side is, `g` being the variable's component
///        of the Lagrangian gradient. 0 where no side is active; at most one term is nonzero.
///        A point beyond its side is charged nothing here (feasibility charges it).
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

/// @brief What the convergence test says of a point: it passes, only the variable bounds' price
///        times distance keeps it from passing, or something else does.
enum class TestReading { kPasses, kBoundProductsOnly, kFails };

/// @brief The SHARED declared diagnostics of one point, taken at the moment the
///        engine still holds the evaluation they are computed from.
///
/// THE WHOLE REASON THIS TYPE EXISTS is that the four shared diagnostics
/// (solver/solve_result.h) must be computed from a STASHED evaluation and
/// never from a fresh one: a fresh evaluation at the exit would move
/// `evals_full` on every solve and break the counter identities the tests pin. Some
/// of this driver's exits return a point whose evaluation has already gone out
/// of scope by the time `finish` runs -- the budget-best iterate, and the
/// restored point, whose evaluation is a local of `enter_restoration`. Each such
/// site fills one of these while the evaluation is live.
///
/// It carries the four SCALARS plus copies of `ce`/`ci`, not an `NlpEval`: the
/// scalars are all the diagnostics need, and the two vectors are what the
/// result reports beside them. No sparse block is copied.
struct DeclaredDiagnosticsStash {
    /// False when no finite evaluation of the point existed. Every field below
    /// is then meaningless and the result reports NaN and empty blocks.
    bool measured = false;
    /// TRUE when the DUAL half -- `d.stationarity` and `d.complementarity` --
    /// was measured at prices this stash also names below.
    /// False on an exit that cleared its multipliers AFTER the measurement:
    /// the primal half still describes the point, the dual half describes
    /// prices nothing will report.
    bool duals_measured = false;
    /// The four, over the declared problem.
    detail::DeclaredDiagnostics d;
    /// The declared constraint residuals at the same point.
    Vec ce, ci;
    /// THE PRICES THE DUAL HALF WAS MEASURED AT. `finish`
    /// compares them against the vectors it ends up EXPORTING -- the sign
    /// sweep and the row/objective scale map both run after a stash is taken -- and
    /// reports the dual half only when they are the same prices. Empty when
    /// `duals_measured` is false.
    Vec lambda_i_at, z_at;
    /// THE SAME DUAL HALF AT THE PRICES THE SIGN SWEEP WILL EXPORT.
    /// `finish` sweeps negative inequality prices to zero after the
    /// stash is taken, and the dual half above then describes prices the caller is not
    /// handed. When the sweep would move any entry of `lambda_i_at`, the stash also
    /// measures the point at the swept vector -- grad L moved by Ji^T (swept - lambda_i),
    /// read off the evaluation already in hand, no model call -- so an exit at a swept
    /// price still reports a measured stationarity and complementarity. Empty (and
    /// `swept_measured` false) when the sweep moves nothing or no dual half was measured.
    bool swept_measured = false;
    Vec lambda_i_swept_at;
    double stationarity_swept = std::numeric_limits<double>::quiet_NaN();
    double complementarity_swept = std::numeric_limits<double>::quiet_NaN();
    /// THE BOUND PRICES FORMED AGAIN AT THE SWEPT PRICES, from grad L there, and the dual half
    /// with them: what `finish` returns where the bound prices are this measurement's own. Set
    /// with `swept_measured`; `z_at` where grad L was formed without the objective's gradient.
    Vec z_reformed;
    double stationarity_reformed = std::numeric_limits<double>::quiet_NaN();
    double complementarity_reformed = std::numeric_limits<double>::quiet_NaN();
};

/// @brief Fills a stash from an evaluation and the KKT measurement taken at the
///        same point.
/// @param ev       The evaluation at @p x.
/// @param kkt      The measurement at @p x, for its `grad_lag` and `z`.
/// @param x        The point.
/// @param lambda_i Inequality multipliers at @p x.
/// @param lo       Declared lower bounds.
/// @param up       Declared upper bounds.
/// @param duals_describe_the_measurement False where the caller has ALREADY
///                 replaced the multipliers `kkt.grad_lag` was measured at --
///                 the failed-restoration-evaluation arm clears them and
///                 returns zeros. The primal half (feasibility_e,
///                 feasibility_i, ce, ci) is still measured and still
///                 reported; the dual half is NaN and no prices are recorded.
/// @param bound_activity_tol Forwarded to compute_declared_diagnostics_from_grad_lag:
///                 the bound activity tolerance that attributes each signed bound
///                 price to its active bound. The solver passes its
///                 feasibility_tol, the tolerance `kkt.z` was formed under.
/// @return The stash; `measured` false when @p kkt is not finite.
DeclaredDiagnosticsStash
stash_declared_diagnostics(const NlpEval &ev, const SqpKkt &kkt, const Vec &x, const Vec &lambda_i,
                           const Vec &lo, const Vec &up, bool duals_describe_the_measurement = true,
                           std::optional<double> bound_activity_tol = std::nullopt);

/// @brief The bound prices a warm start carries: @p z with 0 for every entry that is not finite.
///        A price that was not measured is NaN in the result, which is a report; a warm start is
///        a suggestion, and 0 is no price there. Every place that fills one calls this.
Vec warm_start_prices(const Vec &z);

/// @brief The arithmetic of evaluate_kkt, over the five quantities it reads off
///        its first argument. Evaluates nothing: every model quantity arrives
///        in @p ev, and both public entries forward here.
/// @param n         Variable count.
/// @param me        Equality-row count.
/// @param mi        Inequality-row count.
/// @param lo        Lower bounds.
/// @param up        Upper bounds.
/// @param ev        An evaluation at @p x.
/// @param x         The iterate.
/// @param lambda_e  Equality multipliers.
/// @param lambda_i  Inequality multipliers.
/// @param bound_tol Geometric bound-activity tolerance.
/// @return The measurement; every residual is NaN when SqpKkt::finite is false.
SqpKkt evaluate_kkt_over(Index n, Index me, Index mi, const Vec &lo, const Vec &up,
                         const NlpEval &ev, const Vec &x, const Vec &lambda_e, const Vec &lambda_i,
                         double bound_tol);

/// @brief The same measurement with a PER-VARIABLE activity tolerance: variable i
///        is bound-active within `bound_tol(i)`. The restoration sub-driver's entry, where
///        a slack's tolerance is the violation tolerance in that slack's own units
///        (RestorationModel::bound_activity_tolerance). At a constant vector it is the
///        scalar overload's arithmetic exactly.
/// @throws std::invalid_argument when @p bound_tol does not have @p n entries.
SqpKkt evaluate_kkt_over(Index n, Index me, Index mi, const Vec &lo, const Vec &up,
                         const NlpEval &ev, const Vec &x, const Vec &lambda_e, const Vec &lambda_i,
                         const Vec &bound_tol);

/// @brief A bound-activity tolerance given in the CALLER's variable units, as the engine
///        variable x~ = x / d reads it: a variable is active within tol (caller units) when
///        x~ - l~ <= tol / d. The one rule both the guard and the history rows' caller-unit
///        stationarity apply, so a large factor d cannot turn a point tol / d_j-far inside
///        its bound (in the caller's units, many tolerances inside) into an active one.
inline double engine_activity_tolerance(double caller_tol, double d_j) noexcept {
    return caller_tol / d_j;
}

/// @brief The caller-unit stationarity of a column-scaled iterate (the history rows' measure):
///        the per-variable stationarity residual of evaluate_kkt's arms on the engine
///        grad L, with bound activity read in the caller's units
///        (engine_activity_tolerance), mapped to the caller's units, s_j / (obj d_j), and
///        maxed. NaN when @p k is not finite or a size disagrees.
/// @param k           The measurement of @p x (engine units).
/// @param x           The iterate (engine units).
/// @param lo          Lower bounds (engine units).
/// @param up          Upper bounds (engine units).
/// @param bound_tol   Scalar activity tolerance in caller units, used where @p per_var_tol is
///                    empty.
/// @param per_var_tol Per-variable activity tolerances in caller units, or empty.
/// @param obj         The objective factor (1 without the row layer).
/// @param d           The column factors (x_caller = d * x_engine).
double caller_unit_stationarity(const SqpKkt &k, const Vec &x, const Vec &lo, const Vec &up,
                                double bound_tol, const Vec &per_var_tol, double obj, const Vec &d);

/// @brief The caller-unit stationarity guard's verdict on one measured point.
struct CallerStationarityVerdict {
    /// True when every component passes (and the measurement is finite).
    bool accepted = false;
    /// max_j s~_j / (obj d_j), which is max_j r_j in the caller's units: the smallest
    /// tolerance under which the point passes. NaN when not finite.
    double measure = 0.0;
    /// The component attaining `measure`; -1 when none (n = 0 or not finite).
    Index worst = -1;
    /// bound_price_product per variable over the CALLER'S active set, in engine units (the
    /// caller's product times `obj`; no column factor enters a product). Empty when the guard
    /// could not read the point; `bound_product`, its largest entry, is NaN then.
    Vec bound_products;
    double bound_product = 0.0;
};

/// @brief THE CALLER-UNIT HALF OF THE OPTIMAL TIER on a scaled solve (the row/objective layer,
///        the column layer, or both): the stationarity guard's verdict (unit column factors
///        when no column is scaled) and the one-sided NLP complementarity in the caller's
///        units, the engine's over the objective factor (the row factors cancel in
///        |lambda_j| max(0, -cI_j); no column factor enters a row's value). The bounds'
///        products (price times distance; the column factor cancels) are read over the
///        engine's active set and over the caller's.
struct CallerOptimalVerdict {
    CallerStationarityVerdict stationarity;
    /// The complementarity in the caller's units; NaN when the measurement is not finite.
    double complementarity = 0.0;
    /// complementarity <= the tolerance it was read against.
    bool complementarity_accepted = false;
    bool accepted() const { return stationarity.accepted && complementarity_accepted; }
    /// The refusal window's reading of a refused point: the stationarity guard's measure when
    /// it alone refused, the caller-unit complementarity when it alone refused, the larger of
    /// the two when both did (each is read against the same tolerance).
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

/// @brief A point at which an end is tested: the point and its prices, the evaluation there and the
/// measurement taken from them, all in engine units. Nothing is owned.
struct MeasuredPoint {
    const Vec &x;                   ///< the iterate
    const Vec &lambda_e, &lambda_i; ///< equality and inequality prices
    const NlpEval &ev;              ///< the evaluation at x
    const SqpKkt &kkt;              ///< the measurement of x at these prices
};

/// @brief THE CALLER-UNIT STATIONARITY GUARD of a scaled solve (unit column factors when no
///        column is scaled): the test an unscaled solve applies, on every component, in the
///        caller's units.
///
/// Let r_j be component j's residual in the CALLER's units (the sided arms of
/// evaluate_kkt over `kkt.grad_lag`, divided by obj * d_j). Component j passes when r_j <= tol;
/// the arithmetic runs in engine units (s~_j <= tol obj d_j).
///
/// THE SIZE OF THE TERMS IS NOT READ. A residual small against |grad f_j| + sum_i |J_ij lambda_i|
/// is a small relative change of the data, but x can still be far from every solution: with
/// min 1e8 x - (1e8 - 0.5) y, 1e8 (x - y) + z = 0 and |z| <= 1 the slope along x = y is 0.5 at
/// every x, and 2.5e-9 of its terms.
/// @param point      The point tested (MeasuredPoint).
/// @param lo         Lower bounds (engine units).
/// @param up         Upper bounds (engine units).
/// @param bound_tol  Scalar activity tolerance in CALLER units, used where @p per_var_tol is
///                   empty. Variable j is bound-active when its distance to the bound,
///                   x~ - l~ in engine units, is at most tol / d_j (engine_activity_tolerance).
/// @param per_var_tol Per-variable activity tolerances in caller units, or empty.
/// @param obj        The objective factor (1 without the row layer).
/// @param d          The column factors (x_caller = d * x_engine).
/// @param tol        The tolerance (common.optimality_tol).
/// @return The verdict; not accepted (it fails closed) unless every block is correctly sized
///         and finite -- x, the prices of both blocks, grad L, d (> 0), obj (> 0), both
///         tolerances (> 0), @p per_var_tol empty or of length n and positive -- and the box
///         NaN-free.
CallerStationarityVerdict caller_stationarity_guard(const MeasuredPoint &point, const Vec &lo,
                                                    const Vec &up, double bound_tol,
                                                    const Vec &per_var_tol, double obj,
                                                    const Vec &d, double tol);

/// @brief The quasi-definite regularization of the multiplier polish's least-squares system
///        (its columns are normalized to unit 2-norm): delta^2 = 1e-8, the sparse backend's own
///        pivot-perturbation level (MKL's symmetric-indefinite default, iparm[9] = 8), so the
///        regularization the system carries is this one and never the backend's substitute for a
///        smaller pivot. The refinement steps below take it to the unregularized least squares
///        along every direction whose singular value is well above delta; a direction near or
///        below it is under-fitted, and the candidate then fails the re-measurement (the
///        refusal stands). The stationarity witness, which factorizes densely, uses 1e-8.
inline constexpr double kStationarityPolishDelta = 1e-4;
/// @brief Refinement steps of the polish toward the unregularized least squares, after the
///        first solve (the stationarity witness's count).
inline constexpr int kStationarityPolishRefinementSteps = 2;

/// @brief THE MULTIPLIER POLISH a refused scaled convergence takes before iterating
///        on: a least-squares re-estimate of the row prices at the SAME x, in the guard's own
///        per-component weights.
///
/// A column-scaled iteration resolves every engine component only to its own absolute floor
/// (the QP's and the convergence test's tolerances in engine units). A component whose engine
/// terms the scaling made small therefore keeps a caller-unit residual the iteration does not
/// see -- measured on SAWPATH under sqp-qn: x at the optimum to 1e-11, one row price off by
/// 4e-4 of itself, every later major leaving it there. The polish solves
///   min_dlambda || W (r~ + J~_U' dlambda) ||_2,  W = diag(1 / min(1, obj d_j))
/// over the free (not bound-active) components j and the rows U = every equality row and
/// every inequality row with a positive price (the others keep theirs), in engine units. The
/// weight is the reciprocal of the tightest of the engine test (s~_j <= tol) and the guard
/// (s~_j <= tol obj d_j), so a component's weighted residual reads its residual against what
/// a certificate needs of it. Columns of W J~_U' are normalized to unit 2-norm,
/// the system [[I, M], [M', -delta^2 I]] (delta = kStationarityPolishDelta) is factorized once
/// (hven::linear) and refined kStationarityPolishRefinementSteps times toward the unregularized
/// least squares.
///
/// It proposes; it never certifies. The caller re-measures the candidate from scratch and
/// adopts it only when the engine's convergence test and the guard both pass there.
/// @return The candidate prices (engine units), or std::nullopt when nothing could be
///         proposed: a non-finite or mis-sized input, no free component or no row to move,
///         a factorization or solve the backend refused or threw on (any std::exception: a
///         failed solve throws BackendError on either arm), a non-finite
///         solve, or an inequality price the solve drove negative.
/// @param factorizations When non-null, incremented once if the polish reached its
///        factorization (the attempt, whether or not the backend accepted it), so the caller
///        can charge it to the solve's deterministic work accounting.
/// @param sign_screen When false, a candidate with a negative inequality price is returned
///        rather than refused (hessian_free_multipliers drops those rows and solves again).
std::optional<std::pair<Vec, Vec>>
polish_stationarity_multipliers(const MeasuredPoint &point, const Vec &lo, const Vec &up,
                                double bound_tol, const Vec &per_var_tol, double obj, const Vec &d,
                                int threads, hven::linear::DensePolicy dense,
                                Index *factorizations = nullptr, bool sign_screen = true);

/// @brief What describe_failing_test reads: an iterate, its measurement and its multipliers, in
///        engine units.
struct FailingTest {
    const SqpKkt &kkt; ///< a measurement of x; a finite one
    const NlpEval &ev;
    const Vec &x, &lambda_e, &lambda_i, &lower, &upper;
    const Vec &d;                     ///< column factors, one per variable
    const Vec &bound_tol;             ///< per-variable bound activity, or empty
    const ProblemScaling &scaling;    ///< the solve's row and objective factors
    const SpMatRM *hessian = nullptr; ///< exact Hessian, upper triangle, or null
    OptimalityLimits optimality_tol;
    /// common.optimality_tol, always set by the driver.
    std::optional<double> option_optimality_tol;
    double feasibility_tol = 0.0;
};

/// @brief What fails of the convergence test at x, in the caller's units, for the message of a
///        stall: the variable with the largest stationarity residual, the size of its terms and
///        what double precision resolves there; else the row or variable with the largest
///        violation. No number that is not finite is written, and a row or variable is named only
///        by a finite one.
/// @return The words, or an empty string where nothing can be named. No test reads them.
std::string describe_failing_test(const FailingTest &in);

/// @brief The most rows hessian_free_multipliers drops in sign-repair passes before it gives up.
inline constexpr int kHessianFreeMultiplierPasses = 8;

/// @brief MULTIPLIERS WITHOUT SECOND DERIVATIVES: least-squares prices at x over the
///        equality rows and the inequality rows with c_i(x) >= -near_active_tol, the bound-free
///        components weighted as polish_stationarity_multipliers weights them (which solves
///        each pass). A pass whose solve leaves an inequality price negative drops those rows
///        and solves again, at most kHessianFreeMultiplierPasses times.
///
/// It proposes; it never certifies: the caller measures the candidate with the convergence test.
/// Used where the Lagrangian Hessian is not finite at an iterate whose values, gradient and
/// Jacobian are (the first-order test must not need second derivatives).
/// @param measure The caller's KKT measurement at x for given (lambda_e, lambda_i).
/// @return The candidate prices, or std::nullopt when no sign-feasible candidate was found.
std::optional<std::pair<Vec, Vec>>
hessian_free_multipliers(const NlpEval &ev, const Vec &x, const Vec &lo, const Vec &up,
                         double bound_tol, const Vec &per_var_tol, double obj, const Vec &d,
                         double near_active_tol, int threads, hven::linear::DensePolicy dense,
                         const std::function<SqpKkt(const Vec &, const Vec &)> &measure,
                         Index *factorizations);

/// @brief THE REFUSAL STALL WINDOW: a scaled solve whose convergence the caller-unit tests
///        (stationarity guard, complementarity) have refused for this many consecutive majors,
///        with neither the refusing measure (CallerOptimalVerdict::refusal_measure) falling by
///        kRefusalStallFactor nor a polish succeeding, AND with x unchanged to
///        rounding level (guard_x_stationary) across every one of them, ends kStalled with
///        StopReason::kCallerStationarityStalled. The scaled iteration has converged
///        there and has stopped; what is left is below its resolution. An iterate that is
///        still moving restarts the window, as does the entry of an elastic/restoration phase.
inline constexpr Index kRefusalStallWindow = 10;
/// @brief The rounding level of the stasis test, in units of machine epsilon: a refused major
///        left x unchanged when every component moved by at most
///        kGuardStasisRoundingFactor * eps * max(1, |x_j|) (the engine's variables).
inline constexpr double kGuardStasisRoundingFactor = 10.0;
/// @brief True when @p x moved from @p x_prev by no more than rounding level in every
///        component (the stasis test of the refusal window).
bool guard_x_stationary(const Vec &x, const Vec &x_prev);

/// @brief The decrease of the guard's best measure that counts as progress (10%, the
///        restoration stall rule's factor).
inline constexpr double kRefusalStallFactor = 0.9;

/// @brief THE REFUSAL WINDOW of the caller-unit guard (and its stasis rule): fed one
///        (guard measure, x) per refused major, it reports when the window of
///        kRefusalStallWindow refusals has run out, every one of which left x unchanged to
///        rounding level (guard_x_stationary) while the best measure did not fall by
///        kRefusalStallFactor. A refusal at an x that moved, or a measure that fell, restarts
///        the window at that refusal; reset() restarts it from nothing (the entry of an
///        elastic/restoration phase, which moves x and the prices).
class RefusalWindow {
  public:
    /// @return true when this refusal completes the window (the solve ends stalled).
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

/// @brief Measures (x, lambda_e, lambda_i) against the model, reusing an
///        evaluation already taken at the SAME x.
///
/// The model's box is read through the absent-bound rule at @p infinite_bound
/// (by default CommonOptions{}.infinite_bound), so this measures the problem an
/// SqpSolver whose common.infinite_bound is that value solves.
/// @param model     The problem.
/// @param ev        An evaluation at `x`.
/// @param x         The iterate.
/// @param lambda_e  Equality multipliers, size model.me().
/// @param lambda_i  Inequality multipliers, size model.mi().
/// @param bound_tol Geometric bound-activity tolerance (the driver passes
///                  SqpOptions::feas_tol).
/// @param infinite_bound The absent-bound threshold; > 0 (+inf: every finite
///                  value is a real bound).
/// @return The measurement; every residual is NaN when SqpKkt::finite is false.
/// @throws std::invalid_argument if @p infinite_bound is not > 0.
SqpKkt evaluate_kkt(const NlpModel &model, const NlpEval &ev, const Vec &x, const Vec &lambda_e,
                    const Vec &lambda_i, double bound_tol,
                    double infinite_bound = detail::kDefaultInfiniteBound);

/// @brief Convenience overload that evaluates the model itself; it costs one
///        extra model evaluation, so the driver never uses it.
/// @param model     The problem.
/// @param x         The iterate.
/// @param lambda_e  Equality multipliers.
/// @param lambda_i  Inequality multipliers.
/// @param bound_tol Geometric bound-activity tolerance.
/// @param infinite_bound The absent-bound threshold, as the overload above.
/// @return The measurement.
/// @throws std::invalid_argument through eval_nlp, on a mis-sized `x` or a
///         callback return whose shape contradicts the declared dimensions; and
///         as the overload above.
SqpKkt evaluate_kkt(const NlpModel &model, const Vec &x, const Vec &lambda_e, const Vec &lambda_i,
                    double bound_tol, double infinite_bound = detail::kDefaultInfiniteBound);

/// @brief Builds the SQP subproblem at `x`, in the step variable p, from an
///        evaluation already taken at that x.
///
/// The model's box is read through the absent-bound rule at @p infinite_bound
/// (by default CommonOptions{}.infinite_bound), and the subproblem is stamped
/// QpProblem::infinite_bound = +inf -- the subproblem the engine's own seam
/// builds at common.infinite_bound = @p infinite_bound.
/// @param model     The problem.
/// @param ev        An evaluation at `x`; must be finite (the caller's
///                  obligation, not checked here).
/// @param x         The linearization point.
/// @param lambda_e  Equality multipliers the Hessian is formed at.
/// @param lambda_i  Inequality multipliers the Hessian is formed at.
/// @param obj_scale Objective scale applied to the gradient and the Hessian.
/// @param infinite_bound The absent-bound threshold; > 0 (+inf: every finite
///                  value is a real bound).
/// @return The pure linearization: min (obj_scale*grad f)^T p + 1/2 p^T W p
///         subject to Je p = -cE(x), Ji p <= -cI(x), l - x <= p <= u - x, with
///         W the exact Lagrangian Hessian. No trust region is folded into the
///         box, and the solved QpSolution's multipliers are the NLP's with no
///         sign flip.
/// @throws std::invalid_argument if @p infinite_bound is not > 0.
QpProblem build_subproblem(const NlpModel &model, const NlpEval &ev, const Vec &x,
                           const Vec &lambda_e, const Vec &lambda_i, double obj_scale = 1.0,
                           double infinite_bound = detail::kDefaultInfiniteBound);

/// @brief Convenience overload that evaluates the model itself; it costs one
///        extra model evaluation, so the driver never uses it.
/// @param model     The problem.
/// @param x         The linearization point.
/// @param lambda_e  Equality multipliers.
/// @param lambda_i  Inequality multipliers.
/// @param obj_scale Objective scale.
/// @param infinite_bound The absent-bound threshold, as the overload above.
/// @return The subproblem.
/// @throws std::invalid_argument through eval_nlp, on a mis-sized `x` or a
///         callback return whose shape contradicts the declared dimensions; and
///         as the overload above.
QpProblem build_subproblem(const NlpModel &model, const Vec &x, const Vec &lambda_e,
                           const Vec &lambda_i, double obj_scale = 1.0,
                           double infinite_bound = detail::kDefaultInfiniteBound);

/// @brief The QP model's predicted objective decrease along a step.
/// @param qp The subproblem the step came from.
/// @param p  The step; must have size qp.n().
/// @return delta_m_f(p) = -(g^T p + 1/2 p^T W p) over the subproblem's own
///         objective data; positive on a model that promises progress.
/// @throws std::invalid_argument if `p` is mis-sized.
double predicted_decrease(const QpProblem &qp, const Vec &p);

/// @brief Builds a cold-start active-set seed from the subproblem's own
///        geometry, naming the rows and bounds that are already tight at x0.
/// @param qp       The first subproblem of a cold solve.
/// @param feas_tol Activity tolerance; a row or bound within it counts as tight.
/// @param seed     Receives the seed, populated in place.
/// @param rows     Receives the count of seeded inequality rows.
/// @param bounds   Receives the count of seeded bounds.
/// @return True iff the seed names anything at all; a seed naming nothing is
///         not offered to the engine.
bool crash_basis_seed(const QpProblem &qp, double feas_tol, QpSolution &seed, Index &rows,
                      Index &bounds);

/// @brief evaluate_kkt over a SEAM's dimensions and materialized box -- the
///        entry the driver's major loop uses.
/// @param seam      The aggregate seam; taken by const reference because this
///                  measurement evaluates nothing.
/// @param ev        An evaluation at `x`.
/// @param x         The iterate.
/// @param lambda_e  Equality multipliers.
/// @param lambda_i  Inequality multipliers.
/// @param bound_tol Geometric bound-activity tolerance.
/// @return The measurement, under the model-taking overload's contract.
SqpKkt evaluate_kkt(const AssemblyEvalSeam &seam, const NlpEval &ev, const Vec &x,
                    const Vec &lambda_e, const Vec &lambda_i, double bound_tol);

/// @brief May the driver shrink the radius and re-solve after a failed
///        subproblem, rather than giving up?
/// @param qp        The subproblem that failed.
/// @param qs        Its result.
/// @param bound_tol Bound-activity tolerance, applied as a band OUTSIDE each
///                  bound (the driver passes SqpOptions::feas_tol).
/// @return True only for a kNumericalError or kIterationLimit exit whose `x` is
///         correctly sized, finite and inside the box; false for kOptimal and
///         kInfeasible, which are answers rather than failures.
bool qp_failure_is_retryable(const QpProblem &qp, const QpSolution &qs, double bound_tol);

/// @brief The retries of a failed subproblem, in the order they are tried; a bit set. A rung of the
///        retries is one of the ways to solve a failed subproblem again.
enum class RetryRung : std::uint8_t {
    kNone = 0,
    kShrink = 1,         ///< R1: radius x kTrShrinkFactor, seed = the failed working set.
    kCold = 2,           ///< R2: no seed, radius unchanged.
    kAlgebra = 4,        ///< R3: the other working-set algebra on a dedicated walk engine.
    kRegularization = 8, ///< R4: primal regularization x kRetryRegularizationFactor.
};
inline constexpr double kRetryRegularizationFactor = 100.0;
inline constexpr double kRetryRegularizationCap = 1e-4;

/// @brief What the rung choice reads off one failed walk solve.
struct RetryRungInputs {
    std::uint8_t used = 0;      ///< Rungs taken since the last answer (RetryRung bits).
    bool window_active = false; ///< The failed solve's trust-region window was active.
    /// ||qs.x||_inf of the failed solve: 0 when unusable, infinite when not known (x_stands_in).
    double step_inf = 0.0;
    double shrunk_radius = 0.0; ///< The radius R1 would shrink to.
    bool warm_nonempty = false; ///< The failed solve had a non-empty working set or a made start.
    bool walk_owned = true;     ///< The walk answered the failed subproblem, and would again.
    bool dependent_or_zero_motion = false; ///< A dependent-blocker or zero-motion termination.
    double primal_regularization = 0.0;    ///< The configured primal regularization.
};

/// @brief The first rung not yet used whose skip rule does not apply; kNone when none is left.
RetryRung choose_retry_rung(const RetryRungInputs &in);

/// @brief R4's primal regularization: `min(kRetryRegularizationCap, 100 * configured)`.
double retry_regularization(double primal_regularization);

/// @brief The convergence test's feasibility gates, measured at one point:
///        the engine-unit inf-norm (`kkt.feasibility`) every solve applies and, on a row- or
///        column-scaled solve (`caller_guard`), the caller-unit measure the test also requires.
///        THE ONE PLACE the driver spells "feasible by the convergence test": the restoration
///        no-worse exit, its retained-rows retry and the no-restoration rule read
///        it, and so does the convergence test itself. Every comparison is negation-safe: a NaN
///        reading is never within a tolerance, never no worse, never an improvement.
struct FeasibilityGates {
    double engine = std::numeric_limits<double>::quiet_NaN();
    double caller = std::numeric_limits<double>::quiet_NaN();
    bool caller_guard = false;

    bool engine_within(double tol) const { return engine <= tol; }
    /// True when no caller-unit gate applies (an unscaled solve), else the gate itself.
    bool caller_within(double tol) const { return !caller_guard || caller <= tol; }
    /// Off its rows: the violation @p h above @p tol, or, on a scaled solve, some row or bound
    /// above it in the caller's units. A point is feasible only if it is in those too.
    bool off_rows(double h, double tol) const { return h > tol || !caller_within(tol); }
    /// Every active gate within @p tol: the point the convergence test calls feasible.
    bool within(double tol) const { return engine_within(tol) && caller_within(tol); }
    /// The one that the solve reports (SolveResult::feasibility): in the caller's units.
    double reported() const { return caller_guard ? caller : engine; }
    /// No worse than @p entry in the reported feasibility. The point reported by a failed
    /// restoration must satisfy this. False for a NaN on either side.
    bool no_worse_than(const FeasibilityGates &entry) const {
        return reported() <= entry.reported();
    }
    /// A restoration that did its job against @p entry: every active gate either strictly below
    /// the entry's or already within @p tol.
    bool improves_on(const FeasibilityGates &entry, double tol) const {
        return (engine < entry.engine || engine <= tol) &&
               (!caller_guard || caller < entry.caller || caller <= tol);
    }
};

/// @brief The no-restoration rule for a solver failure at a feasible point: the
///        subproblem ended kNumericalError or kIterationLimit -- a solver failure, not a verified
///        infeasible linearization -- at a point the convergence test calls feasible (all its
///        feasibility gates, @p feasible). Restoration has nothing to
///        restore there; the driver ends the solve with the subproblem failure instead of
///        requesting it.
bool subproblem_failure_at_feasible_point_applies(QpStatus qp_status, bool feasible);

/// @brief The trust-region floor exit's conjuncts: the point is feasible by the
///        convergence test (@p feasible: every active feasibility gate within tolerance,
///        `FeasibilityGates::within`, so the caller-unit gate of a scaled solve is read too) and
///        the last rejected step's predicted decrease is at most
///        `kNoiseFloorFactor * eps * max(1, |f|)`. A NaN @p pred or @p f refuses.
bool trust_region_floor_exit_applies(bool feasible, double f, double pred);

/// @brief Project a failed subproblem's iterate onto its box, the trust-region window
///        `[-window, window]` included where it meets the box.
/// @return True when any coordinate moved.
bool project_onto_subproblem_box(const QpProblem &qp, double window, Vec &x);

/// @brief What project_step_onto_box did to one trial.
struct BoxProjectedStep {
    /// Some coordinate of the step was clamped: p' != p.
    bool step_changed = false;
    /// The trial point is not the bitwise sum x + p: the step was clamped, or a coordinate of
    /// x + p' rounded outside its bound and was set to the bound.
    bool point_changed = false;
    /// ||p - p'||_inf / ||p||_inf (0 when nothing was clamped or p = 0). At most 1 when x is
    /// inside its box, because the clamp moves each coordinate toward 0 and never past it.
    double relative_change = 0.0;
};

/// @brief THE TRIAL'S BOX (v0.2.2): projects a step onto the variable box around @p x and forms
///        the trial point, which lies inside the box exactly in floating point.
///
/// p'_i = min(max(p_i, lo_i - x_i), up_i - x_i), then x_trial = x + p'; wherever the clamp moved
/// p_i, x_trial_i is set to the bound it was clamped to, and wherever x_i + p'_i rounds outside
/// [lo_i, up_i] it is set to the bound it crossed. So lo <= x_trial <= up holds exactly. An
/// infinite bound clamps nothing, and a fixed variable (lo_i = up_i) lands on its value. When
/// nothing is clamped and nothing rounds outside, @p p is untouched and @p x_trial is the bitwise
/// sum x + p. A non-finite p_i is left as it is (the driver refuses such a step before this).
///
/// @param x       the iterate.
/// @param lo,up   the box, the size of @p x.
/// @param p       the step, replaced by p'.
/// @param x_trial the trial point, written whole.
/// @throws std::invalid_argument if the sizes differ.
BoxProjectedStep project_step_onto_box(const Vec &x, const Vec &lo, const Vec &up, Vec &p,
                                       Vec &x_trial);

/// @brief May a top-level exit with @p status and @p reason be labelled kAcceptable?
/// @return True for the failure exits the label is defined over: kNumericalError beside
///         kSubproblemFailure, kRestorationRefused, kRestorationFailed or kRestorationNoClaim, and
///         kStalled beside kSubproblemIterationLimit, kTrustRegionFloor, kRestorationStalled or
///         kCallerStationarityStalled (labelled only when the caller-unit guard passes at the
///         acceptable stationarity tolerance). False for every other
///         pair -- the limits, interrupts, kInfeasible and the non-finite exits name a cause the
///         caller acts on.
bool sqp_exit_is_labelable(SolveStatus status, StopReason reason);

/// The NLP termination's dual-sign conjunct is ALWAYS ON in every
/// shipped build. HVEN_MEASURE_NO_NLP_DUAL_SIGN (a compile definition, set only on the measurement
/// binary that reports the conjunct's own effect; never an option) turns it off.
#ifdef HVEN_MEASURE_NO_NLP_DUAL_SIGN
inline constexpr bool kNlpDualSignConjunct = false;
#else
inline constexpr bool kNlpDualSignConjunct = true;
#endif

/// @brief The dual-sign conjunct: @p kkt.dual_sign <= @p tol (NaN fails), or true when the
///        measurement switch has it off.
inline bool dual_sign_within(const SqpKkt &kkt, double tol) noexcept {
    return !kNlpDualSignConjunct || kkt.dual_sign <= tol;
}

/// @brief The slope rule of a verdict where the solve ran in the caller's units. The convergence
///        test and the infeasible exit (infeasible_exit_fault) both call it; on a scaled solve both
///        call caller_stationarity_guard. A NaN measure never passes.
inline bool stationarity_within(const SqpKkt &kkt, double tol) noexcept {
    return kkt.stationarity <= tol;
}

/// @brief Why a point may not be reported kInfeasible with StopReason::kNone.
enum class InfeasibleExitFault {
    kNone,           ///< The statement holds.
    kNotMeasured,    ///< A size is wrong, or a row, a derivative, a price or x is not finite.
    kNoViolation,    ///< No row is violated by more than twice the feasibility tolerance.
    kRowMultipliers, ///< A row's multiplier does not fit its violation.
    kSlope,          ///< The slope of the total violation misses the tolerance within the box.
    kSlopeOfRest,    ///< It passes there, but it is not small against the violation that is left.
    kBoundPrices,    ///< The slope passes there, but the bound prices miss it.
    kSlopeOfActive,  ///< It passes only with the price of a row that is neither violated nor active
                     ///< to the feasibility tolerance, or without that of a violated one. Never
                     ///< from infeasible_exit_fault: the second-order check finds it.
    kRounding,       ///< All of that holds, but the violation may be the rows' own rounding. Never
                     ///< from infeasible_exit_fault: it needs second derivatives.
    kNotChecked,     ///< All of that holds, but the second-order check has not run there. Never
                     ///< from infeasible_exit_fault, which reads the point alone.
};

/// @brief THE INFEASIBLE EXIT'S STATEMENT, tested at one point: x is a stationary point of the sum
///        of the violations of EVERY row over the box, and the prices show it. It knows nothing of
///        how the point was reached, or of the rows that a phase carried.
///
/// With f and t the two tolerances and every row in the caller's units:
///  - some row is violated by more than 2 f;
///  - an equality price is in [-1, 1] to t, and within t of the sign of its residual where that
///    exceeds 2 f in size;
///  - an inequality price is >= 0, at most 1 + t, within t of 1 where the row is violated by more
///    than 2 f, and its product with the row's slack is at most t;
///  - the slope Je' lambda_e + Ji' lambda_i passes the slope rule of the convergence test against
///    the box, and so does its difference to @p z in every component;
///  - the slope is small against the violation that is left (relative_end_test.h).
///
/// THE SLOPE IS READ AS IT IS, never against the size of its terms, also where the linearization
/// at x has no solution in the box: that proof certifies the word (infeasibility_certified), it
/// does not replace the slope. x^2 - 1 = 0 in |x| <= 100 at x = 0.001: the linearized row needs a
/// step of 500, the slope is 0.002, and x = 1 is feasible.
///
/// WHAT IT GUARDS. The phase's sub-solve runs in the solve's columns and is not told their
/// factors, so on a column-scaled solve its "optimal" is a slope in scaled units, which can pass
/// where the caller's is far above the tolerance. This test alone keeps that from being reported
/// as kInfeasible.
///
/// WHY 2 f. A converged phase leaves each of its rows within f and prices a row's slack only where
/// that carries more than f, so up to 2 f it says nothing about a price. A row within 2 f counts as
/// satisfied and may have any price of its interval, 0 included.
/// @param rows            Rows and Jacobians at @p x, rows in the caller's units, columns in the
///                        solve's. The objective in it is not read.
/// @param column_factors  Null where the solve ran in the caller's units; else its column factors,
///                        ones where only rows were scaled.
/// @param column_units    The factors of x_caller = d x, null for none: what the last test reads.
InfeasibleExitFault infeasible_exit_fault(NlpEval rows, const Vec &x, const Vec &lo, const Vec &up,
                                          const Vec &lambda_e, const Vec &lambda_i, const Vec &z,
                                          double feasibility_tol, double optimality_tol,
                                          const Vec *column_factors,
                                          const Vec *column_units = nullptr);

/// @brief The fault in words, for the result message; empty for kNone.
const char *infeasible_exit_fault_words(InfeasibleExitFault fault);

/// @brief The acceptable tier as the engine reads it: SqpOptions::termination with each
///        acceptable tolerance raised to its convergence counterpart when below it
///        (stationarity and complementarity: common.optimality_tol; equality and inequality:
///        common.feasibility_tol), so the tier is never tighter than convergence. The one place
///        the acceptable tolerances are read; an options dump still prints the caller's values.
SqpTerminationOptions effective_acceptable_tolerances(const SqpOptions &opts);

/// @brief Does a returned point pass SqpOptions::termination's acceptable tier, in the
///        engine's units (on a scaled solve the label also needs
///        SqpSolverImpl::acceptable_in_caller_units)?
/// @param kkt           The convergence test's own measurement at the point (engine space):
///                      its stationarity and complementarity are read.
/// @param feasibility_e The declared equality residual at the point, caller units.
/// @param feasibility_i The declared inequality residual (box included), caller units.
/// @param t             The tier (effective_acceptable_tolerances()).
/// @return False when @p kkt is not finite or any reading is NaN.
bool sqp_point_acceptable(const SqpKkt &kkt, double feasibility_e, double feasibility_i,
                          const SqpTerminationOptions &t);

// --- The semismooth-Newton tier ---------------------------------------------
//
// SqpOptions::qp_mode selects the kernel each subproblem is solved on. kWalk is
// the default; kSsn routes the main subproblem of every major through
// ssn_engine.h and falls back to the walk, once, on any escape.
// See docs/notes/2026-09-header-prose-archive.md §sqp_solver.h.

/// @brief Trust-region slack the SSN certifying exit is allowed, as a multiple
///        of `fb_tol`; derived from ssn_engine.h's own constant rather than
///        restated as a literal.
inline const double kSsnTrViolationFactor = 2.0 * detail::kSsnComplementarityFactor;

/// @brief Does this SSN exit hand back something the funnel may use as a
///        trial step?
/// @param res    The kernel's result.
/// @param fb_tol The SsnOptions::fb_tol the solve ran at.
/// @return True only when the escape reason is kNone, the status is kOptimal,
///         and the point is finite and inside the trust region to within
///         kSsnTrViolationFactor * fb_tol.
bool ssn_exit_is_a_usable_step(const SsnResult &res, double fb_tol);

/// @brief Re-presents an SSN result as the QpSolution the driver's step and
///        warm-start paths consume.
/// @param res A usable SSN exit (see ssn_exit_is_a_usable_step).
/// @return The equivalent QpSolution, status kOptimal, with the activity
///         export carried across verbatim.
QpSolution ssn_result_to_qp_solution(const SsnResult &res, const QpExperimental &experimental);

/// @brief Clamp every strictly negative exported inequality price to 0.
/// @param lambda_i The exported inequality prices, swept IN PLACE.
/// @param counters Written, never read: `ssn_sign_swept` gains one per row
///        clamped, `ssn_sign_sweep_max` is raised to the largest magnitude
///        clamped. Both are cumulative across calls.
void sweep_negative_face_prices(Vec &lambda_i, SsnCounters &counters);

/// @brief THE ONE BOUND-PRICE PROJECTION a walk's exported z passes through before any
///        consumer reads its sign as the side it prices.
///
/// `QpSolution::z` is signed (>= 0 at an active lower bound, <= 0 at an active upper one),
/// but the walk reports it to its own tolerance and keeps a wrong-signed price on a bound
/// it has not dropped. Per variable: a price wrong-signed for the side `bound_state`
/// reports (kAtLower and z < 0, kAtUpper and z > 0) becomes 0, and so does a price on a
/// side `qp` does not have (QpProblem::has_lower / has_upper). kFree / kFixed and an
/// absent hint (a `bound_state` not of size n) leave the sign to name the side.
/// @param z           The seeded prices.
/// @param bound_state The seed's activity states, or an empty vector for no hint.
/// @param qp          The subproblem the prices are for (its bounds decide which sides exist).
/// @return The projected prices; `z` unchanged when its size is not qp.n().
Vec project_seeded_bound_prices(const Vec &z, const std::vector<BoundState> &bound_state,
                                const QpProblem &qp);

/// @brief Builds the SSN kernel's start object from the previous
///        subproblem's solution.
///
/// THE BOUND PRICES ARE PROJECTED ONTO THE START CONTRACT. `QpSolution::z` is signed
/// (>= 0 at an active lower bound, <= 0 at an active upper one), but a producer reports
/// it to its own tolerance: the walk keeps a wrong-signed price on a bound it has not yet
/// dropped -- below `optimality_tol`, or of any size at a capped exit -- and its
/// `bound_state` still names the side. `SsnStart::z` reads the sign AS the side, so a
/// negative price at a kAtLower variable would seed the UPPER bound's row, and with no
/// upper bound the engine refuses the start (docs/notes/2026-12-ssn-start-price.md).
/// The rule is `project_seeded_bound_prices`'s: 0 replaces a price the start cannot carry,
/// so every z this returns is accepted by
/// SsnEngine::solve's absent-side check, whatever the seed.
/// @param seed The prior QpSolution, or nullptr for no seed.
/// @param qp   The subproblem the start is for (its bounds decide which sides exist).
/// @return The start object; an empty one when `seed` is nullptr.
SsnStart ssn_start_from_qp_seed(const QpSolution *seed, const QpProblem &qp);

/// @brief The IPQP tier's seed for the entry after a DISPROVED relaxation.
/// @param certified The disproved arm's certified solution (elastic space already projected out).
/// @param qp        The subproblem the next entry will solve.
/// @return A base-warm seed carrying the dual blocks only.
IpqpSeed build_ipqp_disproval_seed(const QpSolution &certified, const QpProblem &qp);

/// @brief The SSN kernel's `fb_tol` for a driver configured at these two
///        tolerances.
/// @param kkt_tol  SqpOptions::kkt_tol.
/// @param feas_tol SqpOptions::feas_tol.
/// @return The kernel tolerance derived from min(kkt_tol, feas_tol), so a
///         feas_tol tighter than kkt_tol is honoured.
double ssn_fb_tol_for(double kkt_tol, double feas_tol);

/// @brief Charges one SSN subproblem's cost to a solve's running totals.
/// @param total The solve's counters, updated in place.
/// @param res   The subproblem's result. Only factorizations and symbolic
///              analyses are folded -- `minor_iters` deliberately is not.
void charge_ssn_subproblem_cost(SqpCounters &total, const SsnResult &res);

/// @brief Charges a face refinement that was paid for and then refused.
/// @param total             The solve's counters, updated in place.
/// @param refined           The refinement's result.
/// @param ssn_budget_charge The probe budget, charged by the same
///                          factorization count.
void charge_refused_face_refinement(SqpCounters &total, const QpSolution &refined,
                                    Index &ssn_budget_charge);

/// @brief Writes the six mode-selection telemetry fields onto a history row,
///        from the QpSolution that is that major's answer.
///
/// Every definition is `SqpMajorRow`'s; nothing is decided here that is not
/// stated on those fields.
///
/// @param qp The subproblem `qs` solves; read for `Ai`, `bi`, `n` and `mi`.
///           Assumed validate()-consistent apart from the two sizes checked
///           here (`bi.size() == mi()`, `Ai.cols() == n()`).
/// @param qs This major's answer. A half whose activity vector does not match
///           @p qp contributes 0 to that half rather than being indexed.
/// @param prev_ineq_active The previous reporting major's row activity; empty
///                         or short means the empty set, which is what the
///                         first reporting major compares against.
/// @param prev_bound_state The previous reporting major's bound states; a
///                         missing entry reads `kFree`. The caller carries both
///                         forward unconditionally.
/// @param slack A caller-owned reused buffer, resized here.
/// @param row The row to write; the six fields are assigned, not accumulated,
///            except the three census counts, which are incremented from
///            whatever the row already holds.
/// @throws std::invalid_argument if @p qp is inconsistent in either size.
void census_major_activity(const QpProblem &qp, const QpSolution &qs,
                           const std::vector<bool> &prev_ineq_active,
                           const std::vector<BoundState> &prev_bound_state, Vec &slack,
                           SqpMajorRow &row);

/// @brief Folds one subproblem's SSN counters into a solve's running total.
/// @param total The running total, updated in place.
/// @param one   The subproblem's counters. The two peaks
///              (`ssn_uncertain_peak`, `ssn_sign_sweep_max`) aggregate by max;
///              every other field sums.
void accumulate_ssn_counters(SsnCounters &total, const SsnCounters &one);

/// @brief Folds one subproblem's IPQP counters into a solve's running total.
/// @param total The running total, updated in place.
/// @param one   The subproblem's counters. `ipqp_rho_demanded_max`,
///              `ipqp_restart_shift_max` and `ipqp_tier_retired_after` fold by
///              max -- the last is a major index, not a count --
///              `ipqp_alpha_p_min` and `ipqp_alpha_d_min` by min,
///              `ipqp_rho_demanded_last` and `ipqp_final_inertia_read` are
///              overwritten, and every other field sums.
void accumulate_ipqp_counters(IpqpCounters &total, const IpqpCounters &one);

/// @brief Adds the work and the diagnostics of one subproblem's answer to a solve's running
///        total, the two folds below included.
/// @param total The running total, updated in place.
/// @param one   The counters of the answer. Called for the major's answer, the retry re-solve, the
///              SOC re-solve and each elastic rung. `k0_reused` and the acceptance and
///              second-order censuses are not here: the driver reads them where it judges the
///              answer.
void accumulate_qp_counters(SqpCounters &total, const QpCounters &one);

/// @brief Folds one walk QP solve's degeneracy-perturbation and cycle-proof memory counters
///        (`perturb_activations`, `perturb_resets`, `perturb_resumes`, `cycle_events`,
///        `cycle_stops`, `point_memory_holds`) into the SQP solve's diagnostics fields of the same
///        names.
/// @param total The running total (`SqpCounters::diagnostics`), updated in place.
/// @param one   The QP solve's counters. Called at every site that folds a walk QP solve: the
///              primary, the retry re-solve, the SOC re-solve, each elastic rung, each restoration
///              sub-solve.
void accumulate_cycle_proof_counters(SqpDiagnosticCounters &total, const QpCounters &one);

/// @brief The same fold for a restoration sub-solve, whose own diagnostics fields are already the
///        sum over that sub-solve's QP solves.
void accumulate_cycle_proof_counters(SqpDiagnosticCounters &total,
                                     const SqpDiagnosticCounters &one);

/// @brief Folds one QP solve's terminal certificate counters into a solve's
///        running total.
/// @param total The running total (`SqpCounters::diagnostics.terminal_certificate`), updated in
/// place.
/// @param one   The QP solve's counters; each TerminalCertificateCounters field sums the same field
///              of `one.terminal_certificate` (generated from
///              `HVEN_TERMINAL_CERTIFICATE_COUNTERS_FIELDS`, so a new field cannot be left
///              unfolded). Called at the five walk fold sites and, through the QP-scale fold below,
///              for every refine_on_face reading.
void accumulate_terminal_certificate_counters(TerminalCertificateCounters &total,
                                              const QpCounters &one);

/// @brief The same fold for a restoration sub-solve, whose own
/// `SqpCounters::diagnostics.terminal_certificate` is
///        already the sum over that sub-solve's readings.
void accumulate_terminal_certificate_counters(TerminalCertificateCounters &total,
                                              const TerminalCertificateCounters &one);

/// @brief The QP-scale fold: a refine_on_face call's terminal-certificate readings added to the
///        QpCounters of the answer it refined (`dst`), so they travel with that answer into
///        SqpCounters whether the refinement was adopted or refused.
void fold_terminal_certificate_counters(QpCounters &dst, const QpCounters &one);

/// @brief True iff this tier exit is a step the routing chain may use.
/// @param res   The tier's result.
/// @param opts  The QpOptions the tier ran under -- its tolerances.
/// @param iopts The IpqpOptions it ran under; `ipqp_converge_slack` is read.
///
/// CURVATURE SOURCE: the subproblem Hessian -- the exact model Hessian under kExact; under
/// SqpHessianMode::kLbfgsDamped the PD quasi-Newton B, so this certifies B, not the NLP.
bool ipqp_exit_is_a_usable_step(const IpqpResult &res, const QpOptions &opts,
                                const IpqpOptions &iopts);

/// @brief Maps a usable tier exit onto the QpSolution the driver routes.
/// @param res The tier's result, already judged usable.
QpSolution ipqp_result_to_qp_solution(const IpqpResult &res, const QpExperimental &experimental);

/// @brief Charges an abandoned tier subproblem's factorization cost.
/// @param total The solve's running counters, updated in place.
/// @param res   The abandoned tier result.
void charge_ipqp_subproblem_cost(SqpCounters &total, const IpqpResult &res);

/// @brief One ladder run's result: the subproblem it built, the rung it stopped
/// on, and the four-flag verdict on that rung. The history-row fields are
/// carried as values so a consumer needs no second read of `qs_e`.
struct ElasticLadderReport {
    ElasticQp elastic;     ///< The augmented problem, at the LAST rung's rho.
    QpSolution qs_e;       ///< The rung the ladder stopped on, AUGMENTED space.
    Vec p_elastic;         ///< Its original-variable block, or Zero(n) if not kOptimal.
    double slack_l1 = 0.0; ///< l1 of the ACTUAL violations at qs_e; 0.0 when not kOptimal.
    /// l1 residual of the rung's OWN rows at qs_e (equalities |.|, inequalities positive
    /// part); 0.0 when not kOptimal. slack_l1 + this bounds the step's linearized violation.
    double rung_residual_l1 = 0.0;
    /// kOptimal, and slack_l1 + rung_residual_l1 within feas_tol, read in the caller's units where
    /// a row is scaled: shut.
    bool closed = false;
    /// The rung handed back closed its rows and was not taken although the rule refuses its
    /// answer: its row and bound multipliers are the unrelaxed subproblem's own. `closed` alone
    /// is not enough, because a rung of the active-set kernel can be taken for its step while
    /// its stationarity was refused.
    bool prices_verified = false;
    /// The rung handed back was taken only for its step: its answer was refused. Its history row
    /// reports kInexact although `qp_status` stays as the driver decided it.
    bool taken_for_step = false;
    /// closed as read in the solver's units alone, where `closed` also reads the caller's; a merit,
    /// read only where the radius may widen.
    bool closed_in_solver_units = false;
    /// kOptimal, and slack_l1 + rung_residual_l1 lies below violation_l1 by at least feas_tol; with
    /// ElasticSeedSource::approach_from by more than ElasticQp::useful_fall. With all_rows given
    /// too, both sides of that fall are read over every row of the model
    /// instead (linearized_violation_all_rows at p_ref and at p_elastic), and the share
    /// kElasticUsefulShare * min(1, r) is taken of the first.
    bool reduced = false;
    bool promises_f = false; ///< kOptimal and predicted_decrease(qp, p_elastic) > 0.
    /// closed || reduced || promises_f. With ElasticSeedSource::approach_from promises_f counts
    /// only at an iterate whose rows are met in the solver's units: elsewhere a step that leaves
    /// rows open and does not approach them is no step. The published methods restore there, and
    /// with f unbounded below such steps never end.
    bool usable = false;
    /// @brief True iff the penalty can no longer lower this step's linearized violation. The final
    /// rung solved kOptimal, and one of two things holds:
    ///
    /// PROVED. The multiplier stop ended the ladder, at any weight: no step that the elastic QP
    /// allows has a violation smaller by more than e (LeastViolationTest). Only with that stop
    /// switched on.
    ///
    /// EVIDENCE. The rung ran at kElasticRhoMax and the preceding rung's violation bound differs
    /// from its own by at most kElasticWeightGainRel (relative to max(1, bound), either sign: flat
    /// within tolerance; a bound that WORSENED by more than the tolerance is not exhausted), or it
    /// had no preceding rung. That is no proof: the l1 penalty is exact only past a threshold the
    /// ladder does not compute, the cap is the largest weight this tier ever tries, and flatness at
    /// the cap does not prove the step minimizes the linearized violation (a step pinned by the
    /// radius on a large objective slope looks flat too).
    ///
    /// The stall early-exit does NOT count: two equal rungs do not say a higher weight cannot help.
    /// False on a last-optimal-rung hand-back.
    ///
    /// NOT THE `exhausted` OF THE HISTORY ROW and of the kElasticExhausted message: those say that
    /// the ladder gave no usable step (!usable).
    bool weight_exhausted = false;
    QpStatus qp_status = QpStatus::kOptimal; ///< qs_e.status, for the history row.
    Index qp_minor_iters = 0;                ///< qs_e's own count, for the row.
    Index qp_factorizations = 0;             ///< qs_e's own count, for the row.
    double step_norm = 0.0;                  ///< inf-norm of p_elastic, diagnostic.
    /// @brief The first rung's penalty, as the placement bound resolved it. Not
    ///        invertible from the report's `elastic` block once the ladder has
    ///        climbed, and the retry rule's own input.
    double rho_0 = 0.0;
    /// Rungs climbed above the first (`elastic_escalations` for this ladder).
    Index rungs_climbed = 0;
    /// The penalty of the rung the ladder stopped on (`rho_0` when it never climbed).
    double rho_final = 0.0;
    /// @brief True iff this ladder's placement was clamped -- by headroom or by
    ///        dual_mu -- i.e. the evidence priced the violation above the rung the
    ///        placement bound allows. Aggregated over a solve by
    ///        SqpCounters::diagnostics.elastic_rho0_ceiling_hits. On a certified-fallback
    ///        report it is the entry's clamp: a retry at the floor carries the
    ///        original attempt's flag.
    bool rho0_ceiling_hit = false;
    /// Report-only: QP minor iterations and factorizations summed over EVERY rung this
    /// ladder solved (`qp_minor_iters`/`qp_factorizations` above are the final rung's alone). On
    /// a certified-fallback report they also include a floor retry's first ladder.
    Index total_minor_iters = 0;
    Index total_factorizations = 0;
};

/// @brief The history and trace row of one elastic ladder.
[[nodiscard]] SqpElasticLadderRow make_elastic_ladder_row(const ElasticLadderReport &report,
                                                          SqpElasticEntry entry,
                                                          QpStatus main_status, bool usable);

/// @brief Where `run_elastic_ladder` takes its FIRST rung's seed from -- a SOURCE, not a mapped
/// point, because the mapping needs the `ElasticQp` the ladder builds inside itself. At most one
/// arm is set; both null is legal and means no hint. NON-OWNING: both must outlive the call.
struct ElasticSeedSource {
    /// The elastic tier's arm: THIS `qp`'s own kInfeasible solve, mapped index-for-index by
    /// `elastic_seed`. A size mismatch degrades to no hint rather than throwing.
    const QpSolution *failed = nullptr;
    /// The certified fallback's arm: the tier escaped with no QpSolution at all, so the seed is
    /// the WORKING SET at the evidence's least-infeasible point (the ratio rule on
    /// its retained duals, geometric activity when they are absent).
    const IpqpInfeasibilityEvidence *evidence = nullptr;
    /// Not a seed: given where a step that leaves rows open must approach them, the runs of
    /// SqpSolverImpl::kernel_alone. The value is the feasibility the convergence test reads at the
    /// iterate (SqpKkt::feasibility).
    std::optional<double> approach_from = std::nullopt;
    /// Given where the QP carries fewer rows than the model: the evaluation at the iterate. With
    /// approach_from an approach is read over its rows.
    const NlpEval *all_rows = nullptr;
};

/// @brief What the active-set kernel did with the subproblems of one solve that stand beside the
///        main one. Internal: no public counter.
///        asked = optimal + inexact + infeasible + the sum of `refused`.
struct SideKernelCounts {
    Index asked = 0;
    Index optimal = 0;
    Index inexact = 0; ///< and accepted
    Index infeasible = 0;
    std::array<Index, static_cast<std::size_t>(KernelQpRefusal::kCount)> refused{};
    Index warm = 0;       ///< of `asked`, those that started from the labels of an answer
    Index iterations = 0; ///< refused ones included, as in factorizations
    Index factorizations = 0;
};

/// @brief The same for the elastic rungs. A rung has a point by construction
///        (build_elastic_subproblem), so `infeasible` is a finding there. It is taken for a failed
///        rung: it is no statement about the subproblem or the problem.
struct ElasticKernelCounts : SideKernelCounts {
    /// Of inexact: those the rule refuses, taken because the step is lower by an estimate.
    Index taken_refused = 0;
    /// Ladders with a rung that has no answer: ended by the last answered rung, or without one.
    Index ended_by_last_answer = 0;
    Index ended_without_answer = 0;
    /// Failed ends of the main QP that the adapter took as a rung's start, and those it refused.
    Index started_from_failed = 0;
    Index failed_end_refused = 0;
};

/// @brief The active-set kernel as the engine of a ladder's rungs.
struct ElasticRungKernel {
    KernelQpAdapter &adapter; ///< a rung has a shape of its own: not the main subproblem's adapter
    const std::atomic<bool> *stop = nullptr;
    ElasticKernelCounts &counts;
    std::optional<std::chrono::steady_clock::time_point> deadline;
    double row_limit = 0.0; ///< of the rungs of this entry; 0: the option (qp_row_limit.h)
    /// The failed end of the main QP for the first rung, or null. Read only on the first rung.
    const kernel::KernelStart *failed_end = nullptr;
};

/// @brief What an elastic ladder needs from the solver beyond its problem and its options: where it
/// traces, the other engines a rung may go to, the accuracy asked of the rows, and what its rungs
/// report to. A default-constructed value is the walk's ladder with no cap and nothing noted.
struct ElasticLadderServices {
    /// Non-null makes each rung's walk write its own `qp.mode` line at site `elastic_rung`.
    TraceSink *trace = nullptr;
    /// Non-null hands EVERY rung to the interior-point kernel instead of the walk's engine
    /// (`SqpOptions::elastic_rung_engine == kTier`), with that engine's own `warm_carry()` as the
    /// rung-to-rung chain and its status derived from `ipqp_exit_is_a_usable_step`. The engine
    /// passed here must carry `tr_radius = +inf` in its own QpOptions: the tier resolves the
    /// override sentinel to that field and would otherwise window the slack columns a second time.
    IpqpEngine *tier = nullptr;
    /// Non-null under `SqpHessianMode::kLbfgsDamped`: every rung (walk or tier) is solved through
    /// the mixed lift, after the elastic augmentation (the slack columns carry no curvature), and
    /// the exhaustion test's predicted decrease reads B. Null is the exact-Hessian ladder.
    QnLiftBridge *qn = nullptr;
    /// THE ROW-ACCURACY CAP every walk rung is solved under (QpSolveOverrides' two fields of the
    /// same meaning; the defaults are no cap). Not read by the tier arm.
    double row_accuracy_cap = std::numeric_limits<double>::infinity();
    Index row_accuracy_eq_rows = -1;
    /// The units that a rung's inexact answer is read in, on a scaled solve.
    const DualSignUnits *dual_sign_units = nullptr;
    /// Where an exception out of a rung's engine, answered as a failed rung, is noted
    /// (inner_boundary.h); null notes it nowhere.
    InnerFailures *failures = nullptr;
    /// Non-null switches the multiplier stop on (LeastViolationTest) and counts what it did: an
    /// open rung whose violation is proved least ends the ladder, with weight_exhausted true.
    ElasticStopCounts *stop = nullptr;
    /// Non-null, with `tier` and `qn` null, hands every rung to the active-set kernel
    /// (ElasticRungKernel); the walk is not asked. The first rung starts from the main QP's failed
    /// end if there is one, else from the walk's seed; the next ones go on from the last rung's
    /// point, and every row that misses the reference point by more than qp.feasibility_tol is
    /// relaxed. A rung without an answer ends the ladder with the last answered one, or as a failed
    /// rung if there is none. certified_feasibility_fallback does not read it.
    ElasticRungKernel *kernel = nullptr;
    /// The units of the caller's rows, on a scaled solve.
    const CallerRowUnits *row_units = nullptr;
};

// Preconditions are documented, not validated: every arm of `seed` degrades to
// "no hint" on a size it cannot use or a block that never fired, and the ladder
// never reads it for a verdict. `approach_from` is no arm and is read for `usable`.

/// @brief Runs the rho ladder to exhaustion and judges the rung it stopped on.
/// @param engine The engine every rung solves with.
/// @param qp     The subproblem to relax.
/// @param seed   Where the first rung's seed comes from; at most one arm set.
/// @param window The radius folded into the elastic box: nonnegative (0 is
///               legal) and finite on the shipped path.
/// @param opts   The driver's options -- the tolerances and the seed rule.
/// @param out    The running counters; every rung folds into them.
/// @param rho_0_override When set, the first rung's penalty, clamped into
///               [kElasticRhoInit, kElasticRhoMax]; it reads no evidence and
///               leaves `rho0_ceiling_hit` false. Otherwise the first rung is
///               rho_0 = max(kElasticRhoInit, min(evidence-priced start,
///               kElasticRhoMax / kElasticRhoFactor,
///               kElasticRhoDualMuSafety / opts.qp.dual_regularization)), and either cap
///               binding sets `rho0_ceiling_hit`. A non-finite or non-positive
///               dual_mu disables that cap. The margin binds the first rung
///               only: the ladder still climbs to kElasticRhoMax.
/// @param services What the ladder needs from the solver (ElasticLadderServices).
/// @return The ladder's report.
/// @throws std::invalid_argument if `window` is negative or NaN, or if an
///         override is NaN or non-positive (+inf is legal and clamps).
ElasticLadderReport run_elastic_ladder(QpEngine &engine, const QpProblem &qp,
                                       const ElasticSeedSource &seed, double window,
                                       const SqpOptions &opts, SqpCounters &out,
                                       std::optional<double> rho_0_override = std::nullopt,
                                       const ElasticLadderServices &services = {});

/// @brief The escape branch's single entry: a bounded two-rung ladder. Rung A is
///        the elastic QP at the evidence's own rho_0; rung B is a cold walk,
///        reached only on a rung A the engine declined. A declined rung A placed
///        above the floor is retried there once, and counts as one activation.
/// @param engine    The engine both rungs solve with.
/// @param qp        The subproblem.
/// @param ev        The NLP evaluation at the current iterate; unread today.
/// @param seed      The seed the ordinary walk would have had, or nullptr;
///                  unread today -- rung A seeds from the evidence, rung B is cold.
/// @param evidence  `fired` gates rung A, the least-infeasible point and its
///                  duals seed it, and `dual_norm_start` places rho_0; nothing
///                  else is read. Its two headline scalars are recorded on @p row.
/// @param overrides The walk's per-solve overrides, the caller's own levers.
/// @param opts      The driver's options -- rung A's tolerances and seed rule.
/// @param window    The radius this solve was given, folded into rung A's box.
/// @param out       The running counters; every rung of rung A folds into them.
/// @param row       This major's history row, annotated with the evidence.
/// @param fallback_report Rung A's report, engaged iff rung A owns the returned
///                  solution.
/// @param verdict   Overwritten on every entry, fired or not: this entry's own
///                  fallback verdict event, which the caller emits.
/// @param services  Handed to rung A's ladder (ElasticLadderServices); `kernel` is not read, and
///                  the row-accuracy cap is the one of @p overrides. A
///                  trace sink makes rung B's cold walk write a `qp.mode` line at site
///                  `fallback_rung_b` at both of its return sites. RUNG B IS THE WALK WHATEVER
///                  `tier` IS: it is the engine's refusal path, and the single-penalty ladder's
///                  body is what carries that refusal. `qn` and `failures` serve rung B too.
/// @return Rung A's step in the original variables, or rung B's walk solution
///         unchanged.
/// @throws std::invalid_argument if `window` is negative or NaN.
QpSolution certified_feasibility_fallback(QpEngine &engine, const QpProblem &qp, const NlpEval &ev,
                                          const QpSolution *seed,
                                          const IpqpInfeasibilityEvidence &evidence,
                                          const QpSolveOverrides &overrides, const SqpOptions &opts,
                                          double window, SqpCounters &out, SqpMajorRow &row,
                                          std::optional<ElasticLadderReport> &fallback_report,
                                          SqpFallbackVerdictTraceEvent &verdict,
                                          const ElasticLadderServices &services = {});

// --- Adaptive dual regularization -------------------------------------------
//
// Caller-visible surface: SqpOptions::adaptive_mu and SqpMajorRow::mu
// (sqp_solver_types.h). The schedule is mu_k = clamp(kAdaptiveMuKappa *
// ||KKT residual||^1.5, kAdaptiveMuMin, kAdaptiveMuMax), quantized to the
// nearest decade and read at the PREVIOUS major's measurement; the first major
// uses the ceiling. Disabled, the driver never touches QpSolveOverrides::dual_regularization.
// See docs/notes/2026-09-header-prose-archive.md §sqp_solver.h.

/// @brief kappa_mu in the adaptive dual-regularization schedule above; named
///        so a future re-derivation has somewhere to change it.
inline constexpr double kAdaptiveMuKappa = 1.0;
/// @brief Floor of the schedule's dual regularization.
inline constexpr double kAdaptiveMuMin = 1e-12;
/// @brief Ceiling of the schedule's dual regularization; equals
///        QpOptions::dual_regularization's own default.
inline constexpr double kAdaptiveMuMax = 1e-8;

// --- The row-accuracy cap (row-accuracy) -------------------------------------
//
// THE INEXACT-SQP CONDITION (Byrd, Curtis and Nocedal, SIAM J. Optim. 19 (2008) 351-369), in the
// funnel's own measure: a QP answer p is an admissible SQP step only if its linearized violation
// h_lin(p) = ||c_E + J_E p||_1 + ||(c_I + J_I p)^+||_1 is at most kappa * h_k, h_k =
// constraint_violation_l1 at the current iterate (engine units, the QP's own units). kappa < 1
// makes p a descent direction for h (D h(x; p) <= h_lin - h_k <= -(1 - kappa) h_k); kappa below
// the funnel's h-type margin kFunnelBeta leaves an h-type trial (12) acceptable at a small enough
// radius (h(x + p) <= kappa h_k + O(||p||^2) <= beta tau). The driver hands kappa * h_k to every
// MAIN-ITERATION walk solve (main, retry ladder, SOC, elastic rungs, the fallback's cold walk) as
// QpSolveOverrides::row_accuracy_cap, under qp.converged_refinement only, and never inside
// a restoration sub-solve (whose own h is the wrapper's slack-absorbed rows, not the parent's
// infeasibility: docs/notes/2026-12-row-accuracy.md). The walk enforces it where it can: past the
// cap, its unregularized terminal polish opens (walk_engine.h, THE ROW-ACCURACY CAP).

/// @brief kappa in the row-accuracy cap above: admissible (0, kFunnelBeta); 0.1 by the
///        derivation and the sensitivity measurement of docs/notes/2026-12-row-accuracy.md.
inline constexpr double kRowAccuracyKappa = 0.1;

/// @brief The row-accuracy cap for an iterate whose infeasibility is @p h: kappa * h, or +inf
///        (no cap) when h is not a finite non-negative number.
inline double row_accuracy_cap_of(double h) {
    return (h >= 0.0 && h < std::numeric_limits<double>::infinity())
               ? kRowAccuracyKappa * h
               : std::numeric_limits<double>::infinity();
}

// --- The seeded dual clamp --------------------------------------------------
//
// On a kSeeded ingest, and only there, an ingested lambda_i(j) still negative
// after the geometric complementarity clear is set to 0 when it lies within
// kSeededDualClampTol and degrades the whole object to kCold when it does not.
// The order -- geometric clear first, clamp second -- is normative.
// See docs/notes/2026-09-header-prose-archive.md §sqp_solver.h.
//
// THE CONSTANT ITSELF MOVED to `warmstart/seeding.h`, beside the
// IPM's own two seeding constants -- three policies, three derivations, one
// header, values DELIBERATELY NOT UNIFIED. It keeps this exact
// namespace-scope spelling, so nothing that names it had to change; this
// public header `hven/sqp/sqp_solver.h` does not pull it in; a consumer
// that names it includes `hven/warmstart/seeding.h`. This implementation
// header includes that file for its own use.

/// The iterate that was left last by a step which a subproblem reached along negative curvature.
struct LeftIterate {
    double f = 0.0;    ///< the objective there, as the solve scales it
    double fall = 0.0; ///< KernelResult::fall_since_left of that subproblem
};
/// Whether the kernel may look for such a step at an iterate with the objective f. It is lower
/// than at the iterate left last, and by at least the funnel's share kFunnelSigma of the fall that
/// was promised there. The first alone excludes a return: the values at the iterates left fall
/// strictly. The second alone does not, because the share can round to nothing.
[[nodiscard]] bool may_leave_again(double f, const LeftIterate &left);

/// What the check of the second order at an optimal end has done (SqpSolverImpl::ask_at_end). None
/// of these words is a claim about the nonlinear problem, kQpPassed and kDiagonalNotAsked neither:
/// the curvature of the Lagrangian comes from multipliers that are themselves computed, and terms
/// of higher order are not looked at.
enum class EndWord : std::uint8_t {
    kNotAsked, ///< there is no such check for this solve, or it did not end so
    /// The subproblem built at the returned x was solved: the kernel calls its solution optimal
    /// without a word of the caller on H (KernelStatus::kOptimal), and the step there, cut to the
    /// bounds, was not seen to fall by curvature (curvature_excess), or is as short as no step. The
    /// step is not taken. Unless H is diagonal, or the certificate was asked for and found, the
    /// second order of the subproblem rests on a factorization in double precision, which through
    /// rounding can pass where there is no minimizer (EndCheckCounts::unproved).
    kQpPassed,
    /// The subproblem was not solved: its Hessian is diagonal without a negative entry, and no
    /// inequality multiplier is negative.
    kDiagonalNotAsked,
    kNotVerified,  ///< no answer that says anything, or no budget for the question
    kNotEvaluated, ///< the Hessian could not be evaluated there, or is not finite
    kWayDownLeft,  ///< a test found a way down by negative curvature, and the solve ends here
    kGoesOn,       ///< no end: the way down is a trial step
};
/// Whether the check has passed, or was not needed for a diagonal Hessian.
[[nodiscard]] constexpr bool nothing_found(EndWord w) {
    return w == EndWord::kQpPassed || w == EndWord::kDiagonalNotAsked;
}
/// The checks of one solve at its optimal ends.
struct EndCheckCounts {
    Index convex = 0; ///< ends not asked: kDiagonalNotAsked
    Index asked = 0;  ///< calls of the kernel, refused ones and those in a smaller region included
    Index iterations = 0;
    Index factorizations = 0;
    Index passed = 0;           ///< of them, kQpPassed
    Index passed_with_step = 0; ///< of these, with a step longer than 0
    Index trials = 0;           ///< answers that became a trial step
    Index left = 0;             ///< ends that the solve has left by such a step
    Index withheld = 0; ///< ways down not taken, by may_leave_again() with the end left last
    bool kept_end_returned = false;    ///< the solve went on, and an earlier end is returned
    EndWord word = EndWord::kNotAsked; ///< on the point that is returned, where that is optimal
    /// With kQpPassed: the second order rests on a factorization in double precision alone, without
    /// a certificate and without the caller's word that H is convex. For the message only: what the
    /// solve does must not depend on whether a certificate was asked for.
    bool unproved = false;
    /// The objective of the end that the solve left last, in the units of the caller, if that end
    /// is not the one returned.
    std::optional<double> f_left_behind;
    bool still_falling = false; ///< the last major took a step, to the lowest objective since
};
/// The clause of the result's message, empty where there is nothing to add. On kOptimal it is about
/// the second order at the point, on any other status about the end that was left.
[[nodiscard]] std::string end_clause(const EndCheckCounts &end, SolveStatus status);

/// Whether the end with the objective `f`, at which the first-order test has just passed again, is
/// returned and not the one that was kept when the solve left it. The lower one is; one at which
/// the check has found nothing (`nothing_found`) also where it is higher by no more than the
/// feasibility tolerance can move the objective, by the smaller amount of the two ends
/// (feasibility_moves_f). At the kept one it has found a way down.
[[nodiscard]] bool new_end_is_returned(double f, bool found_nothing, double moves, double kept_f,
                                       double kept_moves);

/// What the active-set kernel did with the main subproblems of one solve
/// (SqpSolverImpl::use_active_set_kernel).
/// asked = optimal + inexact + infeasible + the refused_*.
struct MainKernelCounts {
    Index asked = 0;
    Index optimal = 0;
    Index inexact = 0; ///< and accepted
    Index infeasible = 0;
    Index infeasible_in_window = 0; ///< of them, where the radius cuts the box
    Index refused_stopped = 0;      ///< kStopRequested or kTimeLimit
    Index refused_limit = 0;
    Index refused_unproved = 0;    ///< infeasible without a proof
    Index refused_uncertified = 0; ///< an end point that failed its tests of feasibility
    Index refused_basis = 0;
    Index refused_inexact = 0;
    Index refused_worse_than_zero = 0; ///< twice above the value of the zero step
    Index refused_other = 0;           ///< a call that ended in an exception included
    Index zero_unproved = 0; ///< answers above the value of the zero step, which misses a row
    Index warm = 0;          ///< of `asked`, those that started from the labels of an answer
    Index iterations = 0;    ///< refused answers included, as in factorizations
    Index factorizations = 0;
    // The refusals that left a point to try, those of them that were tried, and those that were
    // taken.
    Index last_points = 0;
    Index last_points_judged = 0;
    Index last_points_accepted = 0;
    // Where only the second order is not verified (kernel::DescentSearch): the labels released for
    // their curvature, the answers, refused or taken, that leave a way down, and those whose
    // ways down all have length 0. The two flags are those of the last subproblem, and false where
    // another engine made the step from it.
    Index descents_released = 0;
    Index descents_left = 0;
    Index descents_blocked = 0;
    Index descents_withheld = 0; ///< subproblems without the search, by may_leave_again()
    bool descent_left = false;
    bool descent_blocked = false;
    /// The solve ended optimal at x although a subproblem there had gone down by negative
    /// curvature: no step along it was taken, in no region that was asked.
    bool way_down_refused = false;
    /// x moved without the kernel's step: what it said of a way down does not hold there.
    void forget_way_down() { descent_left = descent_blocked = false; }
    /// The check at the end. Its subproblems are in none of the numbers above.
    EndCheckCounts end;
};

/// @brief What the active-set kernel did in one sub-solve of a restoration phase. Internal, for
///        tests and measurements: the counts of SqpSolverImpl beside these are those of the solve
///        that asked for the restoration, and none of the phase is in them.
struct RestorationRunKernelCounts {
    MainKernelCounts main;
    ElasticKernelCounts elastic;
    SideKernelCounts correction;
    /// Whether the sub-solve could still switch to the regularized curvature.
    bool can_switch = false;
};

/// @brief The SQP driver: a trust-region SQP major loop over one QpEngine.
/// Every member below -- and every free function declared above -- is defined
/// in the files of src/sqp/driver/; read their heads before changing this
/// class's structure. (The two constructors joined them
/// when the console members' types became forward declarations.)
class SqpSolverImpl {
  public:
    /// @brief Constructs a driver over the given options.
    /// @param opts The options; validated here.
    /// @throws std::invalid_argument on an option validate rejects:
    ///         a non-positive or NaN kkt_tol/feas_tol, a negative max_iter, a
    ///         non-positive or NaN trust_region_initial (0 is rejected outright; +inf is legal
    ///         and means no trust region), a trust_region_max below trust_region_initial unless
    ///         trust_region_initial is +inf, or a trust_region_min that is non-positive or above
    ///         trust_region_initial or trust_region_max.
    ///
    /// DEFINED IN THE .cpp, like the destructor and for the
    /// same reason: a constructor instantiates the `unique_ptr` members'
    /// deleters for its own unwind path, and the two console members' types are
    /// forward-declared here.
    ///
    /// VALIDATION PRECEDES CONSTRUCTION: the options travel
    /// through `validated()` in the `opts_` mem-initializer, which is ordered
    /// before `engine_`, so a rejected value throws from `validate`
    /// and no engine -- and no backend session -- is ever built.
    explicit SqpSolverImpl(const SqpOptions &opts);

  private:
    /// @brief Validates @p opts and returns it, so that validation happens
    ///        BEFORE any engine is constructed.
    ///
    /// Both constructors build a
    /// `QpEngine` in their mem-initializer lists, and that engine
    /// applies `common.threads` to a `SymmetricFactor` -- which validates its
    /// own count and throws first, with ITS message, for a negative one. A body
    /// `validate(opts_)` therefore ran too late to be the refusal a
    /// caller saw. `opts_` is declared before `engine_`, so routing the options
    /// through here makes the mem-initializer order the guarantee: nothing is
    /// built until the whole SqpOptions value has been accepted. Pinned by
    /// `Threads.ANegativeThreadCountIsRefusedByTheDriverConstructor`.
    static const SqpOptions &validated(const SqpOptions &opts);

    /// The tag the restoration phase's own driver is constructed with. A TYPE
    /// rather than a `bool` parameter: the two
    /// facts about that driver are DIFFERENT facts, and one bool was carrying
    /// both. `allow_restoration_ == false` is "may not restore, so the
    /// recursion stops at one level"; `is_restoration_sub_driver_ == true` is
    /// "this driver is the restoration phase's own, and is the ONE driver that
    /// never prints". The console was keyed on the FIRST, which happens to
    /// select the same driver only because this constructor is private and the
    /// restoration phase is its only caller -- so the condition read as "a
    /// driver that may not restore does not print", which is not a rule this
    /// library has. Nothing outside this class can name the tag, so the
    /// sub-driver constructor stays private and the recursion bound is
    /// unchanged.
    struct RestorationSubDriverTag {
        explicit RestorationSubDriverTag() = default;
    };

    // The restoration phase's own driver is constructed through here: it may
    // not restore (which bounds the recursion at one level) and it never builds
    // a console of its own (the parent's console sees the nested pair at
    // depth 1 and renders none of it). Defined in the .cpp, with the other two.
    SqpSolverImpl(const SqpOptions &opts, RestorationSubDriverTag);

  public:
    // The implementation is pinned in place: neither copyable nor movable. The
    // public `SqpSolver` handle moves; this object never does, because a moved
    // implementation would leave a null `engine_` that every use below
    // dereferences unchecked. The four operations are deleted explicitly so the
    // invariant is a property of the class; the traits are pinned in
    // tests/solver/test_options.cpp.
    /// @brief Deleted: a driver is not copy-constructible.
    SqpSolverImpl(const SqpSolverImpl &) = delete;
    /// @brief Deleted: a driver is not copy-assignable.
    SqpSolverImpl &operator=(const SqpSolverImpl &) = delete;
    /// @brief Deleted: a driver is not move-constructible.
    SqpSolverImpl(SqpSolverImpl &&) = delete;
    /// @brief Deleted: a driver is not move-assignable.
    SqpSolverImpl &operator=(SqpSolverImpl &&) = delete;

    /// @brief Destroys the driver.
    ///
    /// DECLARED HERE AND DEFINED IN THE .cpp: the two console
    /// members above are `unique_ptr`s to forward-declared types, and a
    /// destructor the compiler writes into each consumer would need those types
    /// complete there. Out of line, the deleter is instantiated once, in the
    /// one translation unit that includes `trace/console_trace_sink.h`.
    ~SqpSolverImpl();

    // --- THE STOP REASON AND THE INTERRUPTED SOLVE ------------------

    /// @brief set_options() with experimental.sqp.active_set_kernel set to @p on, for tests and
    ///        measurements. On, the subproblems are the active-set QP kernel's, the walk
    ///        solves none of them. What the kernel keeps of a subproblem for the next one it
    ///        forgets at the start of every solve.
    ///
    /// KNOWN LIMITS. A feasible problem whose violated rows all have very small slopes can end
    /// kInfeasible, with the kernel as without it. infeasibility_certified means the same with
    /// both: the constraints linearized at the returned point have no solution within the bounds.
    /// It does not say that the problem itself has none. With affine equalities and convex
    /// inequalities a feasible problem has feasible linearizations, so it ends uncertified
    /// (rounding in the model's values: linearized_infeasibility.h, THE MARGIN). With other rows
    /// the flag can be true on a feasible problem: xyz = 1 from (1, 0, 1) ends at the origin with
    /// the walk. The trace has no qp.mode line for a subproblem that the kernel answered. The
    /// kernel's steps and factorizations count towards the work limits, also where it gave no
    /// answer.
    ///
    /// @throws as set_options().
    ///
    /// @param on Where the kernel gives no answer to a main subproblem, that is a failed one, with
    ///        the kernel's last point: it can be tried as the step of a failed walk is
    ///        (SqpOptions::qp_failure_step), and the retries ask the kernel again. It is asked on
    ///        the first subproblem of a hot start, too. The rungs of the elastic ladders are the
    ///        kernel's as well, with the multiplier stop (elastic_stop_counts). So are the
    ///        second-order corrections: they start from the labels of the rejected step's
    ///        subproblem, which has the same matrices and radius. Where the correction is not taken
    ///        those labels are put back, and the next subproblem starts from the labels it would
    ///        have had without it. And so are the subproblems, rungs and corrections of a
    ///        restoration phase (A PHASE ON THE KERNEL). A quasi-Newton Hessian above
    ///        advanced.max_lbfgs_full_memory_dimension is solved with the Hessian as a sparse and
    ///        a low-rank part.
    ///        AFTER A REFUSAL, in this order: the kernel's last point as a trial; a smaller radius
    ///        or a cold start, each at most once until it answers, where the kernel is asked again;
    ///        at an iterate off its rows the elastic ladder; the end as a failed subproblem. A
    ///        subproblem that is proved infeasible goes to the ladder at once.
    ///
    /// A PHASE ON THE KERNEL. The problem a restoration phase minimizes is that of a phase of the
    /// walk; the engine and the judge of its steps differ. Each sub-solve has kernels of its own:
    /// no labels and no basis cross between it and the solve around it, since the phase has other
    /// columns, the slacks, and another scaling of the rows. A subproblem of a phase without a seed
    /// starts from the activity of the iterate, where p = 0 is feasible at the start of a
    /// sub-solve; the cold rung after it would be the same solve again and is not taken. The
    /// caller's word on convexity (QpOptions::hessian_known_convex) is about the Hessian of the
    /// caller's own problem and is not passed on. An answer refused for its second order alone is a
    /// step there as in the solve around it (main_kernel_bounds). A
    /// subproblem without an answer is a failed one and switches the phase to the regularized
    /// curvature as a failed walk does. What judges the phase's steps is not the walk's phase's
    /// judge: restoration.h, WHICH JUDGE A RESTORATION PHASE HAS. The phase's stall window
    /// (SqpAdvancedOptions::restoration_stall_factorizations) counts the kernel's minor iterations
    /// (restoration_work).
    void use_active_set_kernel(bool on);
    /// @brief What the kernel did in the last solve; all 0 if it was not asked.
    const MainKernelCounts &kernel_counts() const noexcept { return kernel_counts_; }
    /// @brief The same for the rungs of the elastic ladders; all 0 where the walk solves them.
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

    /// @brief What THE MULTIPLIER STOP OF THE ELASTIC LADDER did in the last solve; all 0 where it
    ///        was off. It is on with experimental.sqp.active_set_kernel, for the solve's
    ///        restoration phases too: a ladder ends at the first rung whose linearized
    ///        violation is proved least by its multipliers (LeastViolationTest), and not only at
    ///        the last weight.
    ///
    /// The step is then that of a lower weight: a higher one has at most the test's e less
    /// violation, and, where the rung is a global minimizer (a convex model), no better model
    /// value. And ElasticLadderReport::weight_exhausted is true at such a weight, so that
    /// elastic_step_requests_restoration can act there.
    const ElasticStopCounts &elastic_stop_counts() const noexcept { return elastic_stop_counts_; }

    /// @brief Why the most recent solve ended, beside its status; see
    ///        StopReason. kException after a solve an exception escaped.
    StopReason last_stop_reason() const noexcept { return last_stop_reason_; }
    /// @brief The words the result message uses for last_stop_reason(): the
    ///        non-finite quantity and where it was met, or the exception's
    ///        description. Empty when the reason needs none.
    const std::string &last_stop_detail() const noexcept { return stop_detail_; }
    /// @brief Why the diagnostics of the returned point are unmeasured although the most recent
    ///        solve kept its status and stop reason: its final measurement failed. Empty
    ///        otherwise; where the failure changed the status, last_stop_detail() says it.
    const std::string &last_unmeasured_reason() const noexcept { return unmeasured_reason_; }
    /// @brief On an uncertified kInfeasible exit, a number M such that every solution of the
    ///        constraints linearized at the returned point moves at least one variable by more
    ///        than M in a direction in which it has no bound
    ///        (detail::LinearizedInfeasibility::distance); empty when none was proved.
    const std::string &last_proved_distance() const noexcept { return proved_distance_; }
    /// @brief For the message of an optimal @p result whose reported residuals, or whose test after
    ///        the sign cut, exceed `optimality_tol`: that it passes only by the relative test, and
    ///        by which multiplier. Empty otherwise.
    std::string relative_test_clause(const SqpResult &result) const;
    /// @brief The exceptions out of the QP engines and the equality basis that the most recent
    ///        solve answered as failed inner solves, a restoration sub-solve's included
    ///        (inner_boundary.h). The result's message is where a caller reads them.
    const detail::InnerFailures &inner_failures() const noexcept { return inner_failures_; }
    /// @brief What a solve an exception interrupted reached (status
    ///        kInterrupted, the majors taken, the current iterate and its
    ///        multipliers in the caller's units and variables, the counters);
    ///        default-constructed when the exception arrived before the major
    ///        loop's state existed. Consumes it.
    SqpResult take_interrupted_result();
    /// @brief The partial result of the most recent solve through the public
    ///        handle that an exception escaped; empty after one that returned.
    ///        See SqpSolver::last_result().
    const SqpResult &last_result() const noexcept { return last_result_; }
    /// @brief Replaces last_result() and drops any interrupted result still
    ///        waiting; the public handle's only writer.
    void set_last_result(SqpResult result) {
        last_result_ = std::move(result);
        interrupted_ready_ = false;
    }
    /// @brief Labels the call an exception ended (kException, @p what).
    void note_exception_stop(std::string what) noexcept {
        last_stop_reason_ = StopReason::kException;
        stop_detail_ = std::move(what);
        unmeasured_reason_.clear();
    }

    /// @brief Solves from the model's own start_point().
    /// @param model The problem; wrapped in an assembly built here.
    /// @return The solution.
    /// @throws std::invalid_argument on a model that cannot describe a
    ///         problem, through the same aggregate-declaration validation the
    ///         explicit-start-point overload below documents -- a malformed
    ///         start_point() included.
    SqpResult solve(const NlpModel &model);

    /// @brief Attaches a ledger for instrumentation; nullptr (the default) is off.
    /// @param ledger       The ledger, or nullptr.
    /// @param label_prefix The label prefix for this driver's records.
    ///
    /// Emits exactly one SqpSolveRecord per public solve() on this instance,
    /// labeled `label_prefix_<n>`, and forwards the same Ledger to this driver's
    /// own QpEngine under `label_prefix_qp`. The restoration phase's nested
    /// driver is never given it, so a solve that restores still emits one record.
    void attach_ledger(Ledger *ledger, std::string label_prefix);

    /// @brief Attaches a trace sink; nullptr (the default) is off.
    ///
    /// THE SINK A SOLVE ACTUALLY WRITES TO IS COMPOSED AT SOLVE ENTRY.
    /// When `common.print_level` says printing is on, the driver builds
    /// its own `ConsoleTraceSink` and fans out over BOTH -- this sink first,
    /// the console second -- and hands the FAN-OUT to every emit site, to the
    /// IPQP engine and to the restoration sub-driver. So a caller's stream is
    /// byte-identical with printing on and off, its depth-1 lines included, and
    /// attaching a console never displaces this sink.
    ///
    /// LEGAL BETWEEN SOLVES ONLY, on `set_options`' rule and for its reason:
    /// the effective sink is fixed for the duration of a solve,
    /// so a change made from inside a callback could not take effect in that
    /// solve anyway, and refusing says so instead of silently deferring.
    /// `IpmSolver::attach_trace` refuses on the same rule.
    ///
    /// THE ONE DRIVER THAT NEVER PRINTS is the restoration phase's own
    /// sub-driver, which this class constructs for itself and no caller can
    /// name. Every other driver builds its console at the tiers
    /// `common.print_level` names -- including one constructed with restoration
    /// disabled, which is a different fact and no longer decides this one.
    ///
    /// @param sink The sink, or nullptr. Forwarded to the internal IpqpEngine;
    ///             this driver additionally emits `ipqp.route` and `qp.mode`
    ///             itself, in the kIpqp dispatch arm.
    /// @throws std::logic_error if a solve is in flight on this driver.
    void attach_trace(TraceSink *sink);

    /// @brief Marks a public solve() as running, for the scope returned. The
    ///        public handle calls it before it touches any state.
    /// @throws std::logic_error if one is running on this driver already: a
    ///         solve started from inside its own user code (a callback, a sink or
    ///         the model).
    [[nodiscard]] PublicSolveScope enter_public_solve();

    /// @brief That refusal alone, for a caller that would change something before
    ///        its first solve (run_continuation poses the model first).
    /// @throws std::logic_error if a public solve is running on this driver.
    void refuse_public_solve_in_flight() const;

    /// @brief Clears the engine records a finished solve reads, so a call refused
    ///        before solve_impl shows nothing of the solve before.
    void clear_call_records();

    // --- The shared per-iteration callback ---
    /// @brief Installs the per-iteration callback both engines take.
    ///
    /// WHEN IT FIRES: once per HISTORY ROW, at the one site that emits them --
    /// after the `sqp.major` trace line and before the push -- so the trace
    /// stream, `SqpResult::history` and the callback are the same rows, in
    /// the same order, in the same CALLER units. Every major records its
    /// iterate exactly once, rejected trials and the non-finite-start exit
    /// included, so the event count equals `history.size()`.
    ///
    /// WHAT THE EVENT DESCRIBES: the ROW BEING PUSHED -- the iterate that major
    /// stood on -- and not the pending commit. `IterationEvent::sqp->depth` is the
    /// restoration nesting: 0 in this solve, 1 inside a restoration sub-solve,
    /// whose events reach the SAME callback through a forwarder this driver
    /// installs.
    ///
    /// WHAT kStop DOES: the stop is LATCHED. On a row that records an ACCEPTED
    /// step it is honoured right after the push, before the commit: the step is not taken and
    /// the solve returns the row's own
    /// point, kInterrupted, the history ending on that row. On any other row it
    /// is honoured before the next subproblem is built, so no QP is solved for
    /// an answer the caller no longer wants; the solve then takes its ORDINARY
    /// terminal exit at the CURRENT iterate and reports kInterrupted. The stop
    /// token (SolveBudget::stop) is polled at the same two points. Precedence at that exit is
    /// converged > interrupted > probe-exhausted > cap: a stop on a CONVERGED
    /// row reports kOptimal (converged beats stop), and under
    /// CommonOptions::return_best an interrupt takes the ordinary exit rather than
    /// the budget-best one, exactly as a probe-budget stop does. A stop
    /// returned INSIDE a restoration sub-solve latches on this driver too, so
    /// no further top-level major runs whichever way that phase returns.
    /// kNumericalError and the QP-failure exit carry their own verdicts and are
    /// not demoted by a stop -- the row is terminal either way.
    ///
    /// The callback may throw; the exception propagates out of solve(), no
    /// `sqp.solve.end` event and no ledger record are emitted for the abandoned
    /// solve (the pair is deliberately non-RAII), the QP-engine records its
    /// subproblems already emitted STAY, and this driver remains usable.
    ///
    /// WHERE THE STOPPED SOLVE ENDS UP. A stop returned on
    /// row `k` is honoured at row `k+1`'s exit conjunction, so the solve
    /// returns AFTER row `k+1`: `history.size() == k + 2`,
    /// `counters.major_iters == k + 1`, and the point returned is the one the
    /// LAST event describes -- the committed point row `k`'s accepted step
    /// reached, measured once and stepped from never. A stop returned on the
    /// PUBLIC call's own terminal row is a no-op: that row's exit and verdict
    /// were already decided when the callback was shown it.
    ///
    /// SETTING OR CLEARING FROM INSIDE THE CALLBACK IS SAFE.
    /// Either call made while the callback is on the stack is DEFERRED: the
    /// stored std::function is left alone until the invocation returns, and the
    /// change is applied at that point (and, failing that -- a callback that
    /// left by throwing -- at the next solve entry). So a callback may disarm
    /// itself and go on touching its own captures.
    ///
    /// @param cb The callback. An empty std::function is the same as clearing.
    /// @brief Installs the per-iteration callback and DECLARES what it reads.
    ///
    /// Everything the default-argument call documents holds here unchanged --
    /// one event per history row, the caller's units, the depth stamping and
    /// the restoration forwarding, what kStop does, the in-flight deferral,
    /// the throw contract. This overload adds ONE thing: @p payload, the mask
    /// of IterationEvent parts this consumer will actually read, and the
    /// driver prepares nothing else.
    ///
    /// WHAT A SCALARS-ONLY CONSUMER GETS, AND WHAT IT SAVES. Under
    /// IterationPayload::kScalars the event carries `iteration`, `depth`, `f`,
    /// `step_norm`, `radius` and `elapsed_seconds`; `x`, `lambda_e`,
    /// `lambda_i` and `z` are EMPTY views, and the four diagnostics are NaN --
    /// which here means NOT REQUESTED rather than not measurable. The driver
    /// then skips the measurement snapshot this engine takes behind its
    /// callback guard: the iterate and its three price blocks copied out, the
    /// engine->caller scaling map applied to them, and the declared-diagnostics
    /// pass beside them. On THIS engine that preparation measured FLAT over
    /// the 27-cell SQP corpus in all three modes
    /// (`docs/notes/data/2026-09-m6-w6-attached-cost/reading.md` section 2) --
    /// the events are per MAJOR and there are few of them -- so the mask is
    /// carried here for ONE SURFACE across both engines rather than because
    /// this engine needed it. The interior-point engine is where it pays.
    ///
    /// A LATER RE-MEASUREMENT CONFIRMS BOTH HALVES
    /// (`docs/notes/data/2026-09-m7-w0-t2-callback-payload/reading.md`): this
    /// corpus is FLAT in both arms (whole-corpus ratios 1.00013 at kAll and
    /// 1.00000 at kScalars, 0 of 27 cells outside 0.99-1.01), while on the
    /// interior engine the same mask removes 57 % of the attached cost. It
    /// does NOT remove all of it there: a residual of about +0.6 % is left
    /// that is not understood and is recorded with its number, not
    /// explained. See IpmSolver::set_iteration_callback.
    ///
    /// WHO THE MASK IS FOR. A benchmark harness that wants per-iteration COUNTS attaches with
    /// kScalars; a consumer that CAPTURES THE TRAJECTORY keeps the default mask, which is what the
    /// default-argument call installs.
    ///
    /// THE MASK RIDES THE CALLABLE: stored beside it, parked through the same in-flight guard,
    /// applied at the same safe point, reset to the default mask by clear_iteration_callback(), and
    /// FORWARDED into a restoration sub-solve with the forwarder itself, so a depth-1 event carries
    /// the same payload as a depth-0 one. Set from INSIDE the callback it takes effect at the NEXT
    /// event, exactly as a replacement callable does.
    ///
    /// AND THAT RULE HOLDS AT DEPTH 1 TOO. A mask changed from inside a RESTORATION
    /// event reaches the sub-driver that is running: the apply point pushes it down the active
    /// sub-driver chain, so the next depth-1 event is prepared under the new mask, widening or
    /// narrowing. An empty callable passed here is a clear, and like a clear it resets
    /// the mask to the default mask whatever this argument says.
    ///
    /// @param cb      The callback. An empty std::function is the same as
    ///                clearing (and, like clearing, resets the mask).
    /// @param payload What this callback reads. kVectors | kDiagnostics is the
    ///                shape every consumer had before this overload existed.
    void set_iteration_callback(IterationCallback cb,
                                IterationPayload payload = kDefaultIterationPayload,
                                CallbackScope scope = CallbackScope::kTopLevel) {
        // AN EMPTY CALLABLE NORMALISES THE MASK TO the default mask. An empty std::function IS a
        // clear, and a clear resets the mask --
        // so storing a narrow mask beside one would leave this driver in a state its own contract
        // says cannot exist. Normalised rather than refused: a caller that always routes through
        // this overload with a stored mask may legitimately pass an empty callable to disarm, and a
        // throw there would punish the idiom the default-argument form already allows.
        const IterationPayload effective = cb ? payload : kDefaultIterationPayload;
        const CallbackScope effective_scope = cb ? scope : CallbackScope::kTopLevel;
        if (callback_in_flight_ || solve_in_flight_) {
            pending_callback_ = std::move(cb);
            pending_payload_ = effective;
            pending_scope_ = effective_scope;
            // WHICH SAFE POINT APPLIES IT (the same rule on
            // both engines). From inside the callback: the statement after that
            // invocation returns -- the callback contract, unchanged. From anywhere
            // else while a solve runs, a SINK METHOD included: the next solve's
            // ENTRY, so the solve in progress is bitwise the solve it would
            // have been without the call.
            //
            // ONE SLOT FOR THIS SETTER AND clear_iteration_callback(), AND THE
            // LAST WRITE WINS: a sink-origin
            // park followed in the SAME solve by a callback-origin call keeps
            // only the second, applied when that callback returns. The most
            // recent request from the caller is the one that takes effect,
            // whoever made it; a queue would replay a stale value after a
            // newer one.
            //
            // THE RESTORATION SUB-DRIVER FORWARDS THROUGH THE PARENT. A set
            // made from inside a callback that the restoration sub-solve
            // forwarded goes through the PARENT's invoke_iteration_callback, so
            // `callback_in_flight_` is set on the parent for the duration and
            // the park is invocation-origin there -- the forwarded semantics
            // are unchanged by the deferral.
            pending_callback_at_entry_ = !callback_in_flight_;
            return;
        }
        // A DIRECT CALL SUPERSEDES ANY PENDING DEFERRAL. A
        // callback that parked a deferral and then THREW never
        // reached the apply point, so the optional is still engaged; without
        // this reset the next solve entry would apply that stale value OVER the
        // callback just installed here.
        pending_callback_.reset();
        pending_callback_at_entry_ = false;
        iteration_callback_ = std::move(cb);
        iteration_payload_ = effective;
        iteration_scope_ = effective_scope;
    }

    /// @brief The scope the installed callback declared, or kTopLevel.
    CallbackScope iteration_scope() const noexcept { return iteration_scope_; }

    /// @brief The problem whose row space an event's `lambda` is composed in,
    ///        or nullptr (the engine's own [lambda_e; lambda_i] concatenation).
    ///        Installed by the public handle for the duration of one solve.
    void set_callback_rows(const Problem *problem) noexcept { callback_rows_ = problem; }
    /// @brief The judge of the public solve in flight; null ends it (FeasiblePointScope).
    void set_feasible_point_judge(const FeasiblePointJudge *judge) noexcept { judge_ = judge; }

    /// @brief Emits `solve.end` for a result the handle has finished (normal return only).
    void emit_solve_end(const SqpResult &result);

    /// @brief The handle's catch clause: if this engine's top-level `solve.begin` went out
    /// and no `solve.end` followed, tells the sink to unwind (non-emitting). No-op otherwise.
    /// (A restoration sub-driver unwinds its own level itself.)
    void abort_trace_solve() noexcept;

    /// @brief The payload mask the installed callback declared, or
    ///        the default mask when none is installed.
    ///
    /// AN OBSERVATION POINT, on ssn_tier_num_threads()'s own
    /// footing: read-only, and it exists so a consumer -- and the suite -- can
    /// see what this driver was told to prepare. It reads the ACTIVE mask, so
    /// a value parked from inside a callback is not visible here until the
    /// safe point applies it, which is the same next-event rule the setters
    /// document.
    IterationPayload iteration_payload() const noexcept { return iteration_payload_; }
    /// @brief Removes the per-iteration callback, and resets the payload mask.
    ///
    /// Deferred to the safe point when called from INSIDE the callback; see
    /// set_iteration_callback(), whose ONE deferral slot this shares -- last
    /// write wins.
    ///
    /// THE MASK GOES BACK TO the default mask, so a later attach through
    /// the default-argument call delivers the full payload and no narrowing
    /// survives a clear.
    void clear_iteration_callback() {
        if (callback_in_flight_ || solve_in_flight_) {
            pending_callback_ = IterationCallback{};
            pending_payload_ = kDefaultIterationPayload;
            pending_scope_ = CallbackScope::kTopLevel;
            pending_callback_at_entry_ = !callback_in_flight_;
            return;
        }
        // See set_iteration_callback(): a direct call supersedes a deferral.
        pending_callback_.reset();
        pending_callback_at_entry_ = false;
        iteration_callback_ = nullptr;
        iteration_payload_ = kDefaultIterationPayload;
        iteration_scope_ = CallbackScope::kTopLevel;
    }

    /// @brief Returns the options this driver runs under.
    ///
    /// READ-ONLY: there is no mutable accessor. Copy it, edit the copy, hand it
    /// back through set_options().
    const SqpOptions &options() const noexcept { return opts_; }

    /// @brief The thread count in force on the SSN tier's live factor, or -1
    ///        when this driver has not built that tier yet.
    ///
    /// AN OBSERVATION POINT. Both tier engines
    /// are LAZY: they are constructed at first use with `opts_.common.threads`,
    /// so a driver that has not run a solve in that tier's `qp_mode` holds no
    /// engine at all and this reads -1. After a solve that DID use the tier it
    /// reads the tier engine's own `num_threads()`, which reads through to the
    /// live backend session -- so it observes the driver-to-tier hand-off
    /// itself, not merely that an engine built with a count keeps it.
    int ssn_tier_num_threads() const {
        return ssn_engine_ == nullptr ? -1 : ssn_engine_->num_threads();
    }

    /// @brief The thread count in force on the IPQP tier's live KKT
    ///        factorization, or -1 when this driver has not built that tier yet.
    /// @see ssn_tier_num_threads(), whose discipline this shares.
    int ipqp_tier_num_threads() const {
        return ipqp_engine_ == nullptr ? -1 : ipqp_engine_->num_threads();
    }

    /// @brief Replaces the whole options value, rebuilding the QP engines.
    ///
    /// TRANSACTIONAL, in this order: validate(o) first; then a REPLACEMENT
    /// QpEngine is constructed into a temporary from `o.qp` and given the same
    /// ledger attachment (and the same solve counter, so the record labels keep
    /// counting rather than restarting at `<prefix>_qp_0`); only then is it
    /// swapped in, the lazily-built SSN and IPQP engines dropped (each holds its
    /// own COPY of the QpOptions, so dropping them is both necessary and
    /// sufficient), and the options adopted. A throw at any point -- validation
    /// or construction -- leaves the previous options AND the previous engines
    /// in force, and the driver usable.
    ///
    /// ONE RULE, NO FAST PATH: a replacement with IDENTICAL options rebuilds
    /// too. What the rebuild costs is this driver's cached K0 border; what it
    /// does NOT cost is a hot handle's reuse, which is keyed on the producing
    /// engine's OPTIONS FINGERPRINT rather than its identity, so a rebuild at
    /// identical options still adopts (detail/qp/walk/walk_engine.h's HotState).
    ///
    /// Legal BETWEEN SOLVES only.
    ///
    /// @param o The replacement options.
    /// @throws std::invalid_argument if validate(o) rejects the value.
    /// @throws std::logic_error if a solve is in flight on this driver (a
    ///         replacement from inside a strategy factory or a callback).
    void set_options(SqpOptions o);

    /// @brief Solves from an explicit start point.
    /// @param model The problem; wrapped in an assembly built here.
    /// @param x0    The starting point.
    /// @return The solution.
    /// @throws std::invalid_argument on a model that cannot describe a problem.
    ///         Wrapping it in an assembly runs the aggregate declaration's own
    ///         validation (model/assembly_declaration.h) before the loop starts,
    ///         which refuses a crossed or NaN box, a start_point() whose size is
    ///         not n(), an eval_hess entry below the diagonal, and a Jacobian or
    ///         Hessian whose dimensions contradict me()/mi()/n(); and, per
    ///         evaluation, a stored-element count or coordinate set that moves
    ///         with x.
    SqpResult solve(const NlpModel &model, const Vec &x0);

    /// @brief Solves from an explicit start point under a caller's work
    ///        ceiling.
    /// @param model  The problem; wrapped in an assembly built here.
    /// @param x0     The starting point.
    /// @param budget The caller's work ceiling, on exactly the terms the
    ///               warm-start overload below states: `max_minor_iterations` is the
    ///               probe budget and `max_iterations`, when non-zero, gives
    ///               an effective major cap of min(it, SqpOptions::max_iter)
    ///               that governs the exit conjunction, the restoration
    ///               refusal and the restoration sub-driver alike.
    /// @return The solution.
    /// @throws std::invalid_argument on the classes the 2-argument overload
    ///         above enumerates.
    ///
    /// EVERY public overload takes a budget; the cold and staged entries once
    /// hardcoded `SolveBudget{}`. With staging retired every warm route is an
    /// overload of its own, and each of them takes a budget.
    SqpResult solve(const NlpModel &model, const Vec &x0, SolveBudget budget);

    /// @brief Solves against an already-built assembly -- the primary path every
    ///        NlpModel-taking overload wraps.
    /// @param nlp_assembly The aggregate to solve over; caller-owned. It owes one
    ///               operation at a time, structural mutation included.
    /// @param x0     The starting point.
    /// @return The solution.
    ///
    /// A COLD solve, unconditionally: with staging retired this
    /// overload has no warm-start source at all, and `x0` is simply the start.
    /// @throws std::invalid_argument only through `nlp_assembly` itself -- this entry
    ///         does not re-check the box, which the assembly validated when it laid
    ///         its structures.
    SqpResult solve(NlpModelAssembly &nlp_assembly, const Vec &x0);

    /// @brief Solves against an already-built assembly under a caller's work
    ///        ceiling -- the primary budgeted path every other overload reaches.
    /// @param nlp_assembly The aggregate to solve over; caller-owned.
    /// @param x0     The starting point.
    /// @param budget The caller's work ceiling; see the model-taking form
    ///               above.
    /// @return The solution.
    /// @throws std::invalid_argument on the classes the 2-argument assembly
    ///         overload above enumerates.
    SqpResult solve(NlpModelAssembly &nlp_assembly, const Vec &x0, SolveBudget budget);

    /// @brief Warm-start ingest against a model, wrapped in an assembly built here.
    /// @param model        The problem to solve.
    /// @param x0           The starting point; ignored whenever `warm` resolves
    ///                     above kCold, where the solve starts from `warm.x`.
    /// @param warm         A prior solve's warm-start object. Never throws on a
    ///                     stale or foreign value: an unusable hash resolves
    ///                     kSeeded and still contributes its values, and a failed
    ///                     ingest gate degrades to kCold.
    /// @param budget      The caller's work ceiling (this argument
    ///                     was `Index max_minor_iterations` before).
    ///                     `budget.max_minor_iterations` is that probe budget verbatim:
    ///                     empty (the default) is no budget, and an engaged value
    ///                     stops the solve at the top of the first major that
    ///                     finds qp_minor_iters >= it without having converged,
    ///                     reporting kWorkLimit and counting the stop in
    ///                     counters.probe_budget_stops. Convergence always wins,
    ///                     the test runs between majors only, and under kSsn the
    ///                     budget also charges the SSN and refinement
    ///                     factorizations.
    ///                     `budget.max_iterations`, when non-zero, gives an
    ///                     EFFECTIVE MAJOR CAP of min(it, SqpOptions::max_iter)
    ///                     -- a caller may tighten this engine's own limit,
    ///                     never loosen it -- and RESTORATION IS BUDGETED FROM
    ///                     THAT CAP, so it cannot spend past the caller's
    ///                     ceiling.
    /// @return The solution.
    /// @throws std::invalid_argument on a model that cannot describe a problem --
    ///         the classes the 2-argument model-taking overload enumerates --
    ///         checked before `warm` is looked at. NOTHING ELSE: the
    ///         two-warm-start-sources refusal this entry used to name went with
    ///         staging. A call names exactly one warm-start
    ///         source, which is its own argument, so two sources for one solve
    ///         is no longer a state that can be reached.
    SqpResult solve(const NlpModel &model, const Vec &x0, const detail::SqpWarmState &warm,
                    SolveBudget budget = {});

    /// @brief Warm-start ingest against an already-built assembly, on the same
    ///        footing as the 2-argument assembly overload above.
    /// @param nlp_assembly       The aggregate to solve over; caller-owned.
    /// @param x0           The starting point; ignored whenever `warm` resolves
    ///                     above kCold.
    /// @param warm         The prior solve's warm-start object; the model-taking
    ///                     overload just above carries the whole ingest contract.
    /// @param budget      The caller's work ceiling, on the terms that overload
    ///                     states.
    /// @return The solution.
    /// @throws std::invalid_argument only through `nlp_assembly` itself (this entry
    ///         does not re-check the box). The two-warm-start-sources refusal
    ///         this entry used to name is gone with staging --
    ///         see the model-taking overload just above.
    SqpResult solve(NlpModelAssembly &nlp_assembly, const Vec &x0, const detail::SqpWarmState &warm,
                    SolveBudget budget = {});

    // --- The PAYLOAD route: the shared protocol, on both engines -----------
    //
    // ONE PROTOCOL, TWO IDENTITIES. The two overloads above take
    // this engine's OWN native object (`warmstart/sqp_warm_start.h`), which is
    // the LABELLED SQP-ONLY entry -- the exact counterpart of the IPM-only KKT
    // hook -- and is the only route to kWarm/kHot. The two below take the
    // SHARED declared-space currency `WarmStart`, which the interior-point
    // engine's own `solve(model, x0, warm, budget)` also takes, which
    // `SolveResult::warm_start` carries, and which is what travels
    // between engines and across a serialization boundary.
    //
    // THE RULE ON THIS ROUTE: identity mismatch REFUSES; pattern and value
    // defects DEGRADE.
    //   * IDENTITY = the block lengths and the `DeclarationKey` stamp, checked
    //     at solve entry against the problem this call binds, both
    //     `std::invalid_argument`, IN EVERY `SqpOptions::qp_mode` -- kWalk,
    //     kSsn AND kIpqp alike (an earlier mode-local cold grade
    //     under kIpqp is RETIRED).
    //   * PATTERN = the structural hash of the assembled QP matrices. A payload
    //     never saw a model and so always carries hash 0: the level a payload
    //     resolves to is CAPPED AT kSeeded, by construction, never by refusal.
    //   * VALUE DEFECTS = the seeded dual clamp band (`kSeededDualClampTol`,
    //     warmstart/seeding.h) -- an inequality price a shade negative is
    //     clamped and counted, a badly negative one degrades the object to
    //     kCold. Unchanged.
    //     ONE VALUE DEFECT DOES NOT DEGRADE, AND SAYING SO MATTERS:
    //     a NON-FINITE entry in a PAYLOAD's core blocks is
    //     REFUSED at the hand-over, not graded down. Only the NATIVE route
    //     degrades a non-finite value (to kCold, unchanged). A payload is
    //     currency that crossed an engine or a serialization boundary, and a
    //     NaN in one is a broken value rather than a stale one.
    //
    // THE MULTIPLIERS-ONLY SEED. A payload whose `primal_` is EMPTY carries
    // multipliers and nothing else; `x0` is the start, and the object still
    // resolves kSeeded (it once did NOT -- an empty primal failed the
    // plausibility gate and silently cold-started, dropping the multipliers).
    // Its hand-over rule is `primal_` and `bound_lmults_` EITHER both empty OR
    // both at the declared primal width. A polish extension on a seed is
    // IGNORED and COUNTED (`SqpCounters::polish_ignored`): its bound duals are
    // stated at the exporter's point, and this solve stands at `x0`.
    //
    // `z` IS NEVER INGESTED FROM ANY SEED on this engine, payload or native --
    // today's rule, restated here because the payload carries a `bound_lmults_`
    // block that looks ingestable and is not.
    //
    // AMBIGUITY, stated once: an lvalue of `SqpWarmState` or of `WarmStart`
    // selects its own overload unambiguously (neither converts to the other,
    // and `SolveBudget` converts from neither). The ONE ambiguous SPELLING is a
    // BRACED third argument -- `solve(assembly, x0, {})` would match
    // `SolveBudget`, `WarmStart` and `SqpWarmState` alike. Spell the type.

    /// @brief Warm-start ingest from the SHARED payload, against a model.
    /// @param model  The problem to solve.
    /// @param x0     The starting point. Used whenever `warm` does not supply
    ///               one -- the multipliers-only form at every level, and any
    ///               form that degrades to kCold.
    /// @param warm   The payload; read, never retained.
    /// @param budget The caller's work ceiling, on the terms the native
    ///               model-taking overload above states.
    /// @return The solution.
    /// @throws std::invalid_argument on a model that cannot describe a problem
    ///         (checked first); if any core block of `warm` holds a non-finite
    ///         value; if `primal_` and `bound_lmults_` are neither both empty
    ///         nor one length; if the `"hven.ipm.polish.v1"` extension is
    ///         duplicated, unreadable, not at the core's widths, or holds a
    ///         non-finite or negative bound dual; if any block is not at this
    ///         problem's declared dimensions; or if the declaration stamp is
    ///         not this problem's -- the last two IN EVERY qp_mode.
    SqpResult solve(const NlpModel &model, const Vec &x0, const WarmStart &warm,
                    SolveBudget budget = {});

    /// @brief Warm-start ingest from the SHARED payload, against an assembly.
    /// @param nlp_assembly The aggregate to solve over; caller-owned.
    /// @param x0     The starting point; see the model-taking form above.
    /// @param warm   The payload; read, never retained.
    /// @param budget The caller's work ceiling.
    /// @return The solution.
    /// @throws std::invalid_argument on the classes the model-taking payload
    ///         overload above enumerates, less the model-box class this entry
    ///         does not re-check.
    SqpResult solve(NlpModelAssembly &nlp_assembly, const Vec &x0, const WarmStart &warm,
                    SolveBudget budget = {});

    // --- Warm-start currency ---
    //
    // The same two entries the interior-point engine carries. This driver binds
    // nothing until a solve() call names a problem, so the currency's two checks
    // -- the block sizes and the stamp -- are made at solve entry, not at
    // staging.
    // The export is `SolveResult::warm_start`, captured at solve exit.

    // stage_warm_start() and the staged_warm_ / warm_staged_ pair it armed were
    // REMOVED. `stage(p); solve(m, x0)` becomes `solve(m, x0, p)`
    // -- the payload overloads above -- which is the same solve with the same
    // checks in the same order, minus the one-shot state between the two calls.
    // The table is in docs/notes/2026-09-m6-w5-migration-guide.md.

  private:
    // The ledger-recording tail every public solve() overload shares: record
    // exactly one SqpSolveRecord if a ledger is attached, and return the result
    // unchanged. `wall_seconds` is measured by solve_at_entry around solve_impl.
    SqpResult record_solve(SqpResult out, double wall_seconds);

    // refuse_two_warm_sources() is gone with staging: a call's
    // warm-start source is now exactly its own argument, so there is no second
    // source to contradict.

    // THE PAYLOAD'S ONE INGEST, shared by both assembly-taking payload overloads:
    // the against-the-problem checks (block lengths, then the declaration
    // stamp, both refusing in EVERY qp_mode), the kIpqp tier seed, and the
    // translation of the declared-space currency into the native `SqpWarmState`
    // the rest of this engine speaks. `x0` is read for the MULTIPLIERS-ONLY
    // form, whose `primal_` is empty and whose start is therefore the call's
    // own. Renamed from consume_staged_warm_start, which read a member.
    detail::SqpWarmState consume_payload(const AssemblyEvalSeam &seam,
                                         const NlpModelAssembly &nlp_assembly, const Vec &x0,
                                         const WarmStart &data);

    // The export's one capture at completion, taken after record_solve returns.
    // A failed internal-consistency check skips the capture and clears the marker
    // rather than throwing; none of those conditions is reachable today.
    void capture_completed_warm_start(SqpResult &out, const AssemblyEvalSeam &seam,
                                      const NlpModelAssembly &nlp_assembly);

    /// @brief The solve, wrapped: validates the arguments, writes
    ///        `sqp.solve.begin`, runs the body, writes `sqp.solve.end` from the
    ///        result, and returns it.
    ///
    /// Validation precedes `begin`, so a refused call writes nothing at all; an
    /// exception from the body skips the `end` emit by construction.
    ///
    /// @param seam         Every model quantity this loop reads arrives through
    ///                     it.
    /// @param nlp_assembly       Rides alongside `seam` because the restoration phase
    ///                     builds a different NlpModel around the model behind
    ///                     it.
    /// @param x0           The start point.
    /// @param warm         The ingested warm start.
    /// @param budget `budget.max_minor_iterations <= 0` means no probe budget; the 4-argument
    /// `solve()`
    ///                     carries that contract.
    /// @return The assembled solution.
    SqpResult solve_impl(AssemblyEvalSeam &seam, NlpModelAssembly &nlp_assembly, const Vec &x0,
                         const detail::SqpWarmState &warm, SolveBudget budget);

    /// @brief The major loop itself, entered only with validated arguments and
    ///        the strategy its caller built.
    ///
    /// Nothing here emits the whole-solve events.
    ///
    /// @param seam         The solve's evaluation seam.
    /// @param nlp_assembly       The model assembly the restoration phase rebuilds
    ///                     around.
    /// @param x0           The start point.
    /// @param warm         The ingested warm start.
    /// @param budget The caller's work ceiling; both members 0 means none.
    /// @param strategy     The globalization strategy, consumed.
    /// @return The assembled solution.
    SqpResult solve_impl_body(AssemblyEvalSeam &seam, NlpModelAssembly &nlp_assembly, const Vec &x0,
                              const detail::SqpWarmState &warm, SolveBudget budget,
                              std::unique_ptr<GlobalizationStrategy> strategy);

    /// @brief The solve-scope state `solve_impl_body` owns, DEFINED IN THE .cpp.
    ///
    /// Forward-declared and nothing more: a `.cpp`-internal shape, not a surface,
    /// and no consumer of this header can name it.
    struct KeptEnd;
    struct SolveState;
    /// The groups of SolveState, and the types they hold.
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

    /// @brief The pre-loop setup.
    ///
    /// Initialises `st` in place -- it never returns state, because the bundle
    /// holds a pointer into itself.
    ///
    /// @param st       The solve-scope state, written in place.
    /// @param seam     The solve's evaluation seam.
    /// @param x0       The start point.
    /// @param warm     The ingested warm start.
    /// @param strategy The globalization strategy, consumed.
    void prepare_solve(SolveState &st, AssemblyEvalSeam &seam, const Vec &x0,
                       const detail::SqpWarmState &warm,
                       std::unique_ptr<GlobalizationStrategy> strategy);

    /// @brief The per-major routing bundle, DEFINED IN THE .cpp.
    ///
    /// Forward-declared and nothing more, exactly as `SolveState` above.
    struct MajorState;
    struct PointInCallerUnits;
    struct QpAnswerRoute;
    struct ElasticReasonsWithoutProof;
    struct TrialJudgement;
    struct RestoredPointReading;
    struct RestorationPhase;

    /// @brief The kSsn dispatch arm.
    ///
    /// Solves this major's subproblem on the semismooth-Newton tier and either
    /// writes `mj.qs` or hands the subproblem to the walk. It emits its own
    /// `qp.mode` line before returning, and it owns the deferred face
    /// refinement's single producer and both of its consumers.
    ///
    /// @param st The solve-scope state.
    /// @param mj This major's routing bundle; `mj.qs` is written on a usable
    ///           SSN exit.
    void route_through_ssn_tier(SolveState &st, MajorState &mj);

    /// Counts one rejected step, by cause, at its position in the run at the iterate.
    static void count_rejected_step(SolveState &st, detail::RejectCause cause);

    /// @brief The kIpqp dispatch arm -- the interior-point routing chain.
    /// @param st              The solve-scope state.
    /// @param mj              This major's routing bundle.
    /// @param seam            The evaluation seam, for the symbolic hoist's epoch.
    /// @param iter            This major's index, for the trace and the escape
    ///                        ladder.
    /// @param tr_shrink_retry True on a pass that did not rebuild the subproblem:
    ///                        it neither re-centres the cross-major carry nor
    ///                        charges the ladder.
    /// @param overrides       The caller's own walk levers, which the certified
    ///                        feasibility fallback runs with.
    ///
    /// This major's row and its `row_qp_mode` are on `mj`, not parameters. It
    /// emits every one of its own trace lines before returning.
    void route_through_ipqp_tier(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam, Index iter,
                                 bool tr_shrink_retry, const QpSolveOverrides &overrides);

    /// @brief The walk invocation -- the one shared successor of the dispatch,
    ///        reached from the kWalk arm, an IPQP retirement, an IPQP domain
    ///        decline, or an SSN hand-off.
    ///
    /// Not the elastic ladder's walk, which runs inside the kIpqp arm with
    /// `walk_owns_this_qp` false and stays there.
    ///
    /// @param st        The solve-scope state.
    /// @param mj        This major's routing bundle; `mj.qs` is written here.
    /// @param warm      The ingested warm start.
    /// @param overrides The caller's own walk levers.
    /// @param offer_hot True to offer the retained hot handle to the walk.
    /// @param use_crash True to seed the first working set from the crash basis.
    // THE ROW-ACCURACY CAP (the note at kRowAccuracyKappa): sets @p o's row-accuracy pair for a
    // main-iteration walk solve at st's iterate -- kappa * h_k over st.subproblem.qp's equality
    // rows -- under qp.converged_refinement outside restoration; leaves it at "no cap" otherwise.
    void set_row_accuracy(const SolveState &st, QpSolveOverrides &o) const;
    /// @brief Whether the QP about to be dispatched is one left unjudged since the last judged
    ///        step, with every input equal bit for bit (asked_subproblems.h). Builds nothing while
    ///        the list is empty.
    /// @param st      The solve-scope state.
    /// @param mj      The major; its asked_* fields hold this dispatch's scalar inputs.
    /// @param compare False: answer false.
    bool repeats_asked_subproblem(SolveState &st, const MajorState &mj, bool compare);
    /// @brief Remembers this major's main QP, unless a step was judged since it was dispatched.
    ///        Called before anything it was asked with changes.
    void remember_unjudged_subproblem(SolveState &st, const MajorState &mj);
    /// @brief At a step of the main QP that is not taken: takes the multipliers and the labels of
    ///        the point that the kernel left on its way to that step. x stays. The caller shrinks
    ///        the region with it, each time.
    /// @return False, with the multipliers and the seed untouched, if there is none, if the step is
    ///         the elastic ladder's, or if the multipliers do not lift to all equality rows.
    bool take_left_end(SolveState &st, MajorState &mj);
    /// @brief At an optimal end: makes the row values of iterate.ev, which are those at
    /// iterate.x, the
    ///        problem's last ones again, for the result's g (SolveResult::g).
    void put_back_row_values(const IterateState &iterate) const;
    /// @brief The inputs of this major's main QP besides its own data.
    detail::SubproblemKey subproblem_key(const SolveState &st, const MajorState &mj) const;
    /// @brief The least-squares estimate of the multipliers (polish_stationarity_multipliers) at
    ///        st.iterate.x, for fit_standing_prices and for the refusal of a scaled solve; its
    ///        factorization is counted.
    std::optional<std::pair<Vec, Vec>> estimate_prices(SolveState &st, const SqpKkt &kkt,
                                                       const AssemblyEvalSeam &seam);
    /// @brief Where only the stationarity fails at x, estimates the multipliers once per x by
    ///        least squares (polish_stationarity_multipliers: over the equality rows and the
    ///        inequality rows that have one) and adopts them only if the whole convergence test
    ///        passes at them.
    /// @return True if adopted: the multipliers and mj.kkt are the new ones.
    bool fit_standing_prices(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam);
    /// @brief detail::describe_failing_test at this major's iterate.
    std::string describe_failing_test(const SolveState &st, const MajorState &mj,
                                      const AssemblyEvalSeam &seam) const;
    void solve_with_walk(SolveState &st, MajorState &mj, const detail::SqpWarmState &warm,
                         const QpSolveOverrides &overrides, bool offer_hot, bool use_crash);

    /// @brief The main subproblem on the active-set kernel (use_active_set_kernel): `mj.qs` is its
    ///        answer, resolved as an answer of the walk is. Without an answer it is a failed
    ///        subproblem, and `mj.qs` is what a failed walk leaves (`mj.kernel_failed`).
    /// @param start The seed the walk would get, or null.
    void solve_with_kernel(SolveState &st, MajorState &mj, const QpSolution *start);

    /// @brief Whether an optimal end of this solve is checked: the kernel and exact second
    ///        derivatives, and not the restoration phase.
    bool end_is_checked() const noexcept;
    /// @brief THE CHECK AT AN OPTIMAL END. The first-order test has passed at `st.iterate.x`, and
    /// `st.subproblem.qp`
    ///        is the subproblem there, with the multipliers of the test. The kernel solves it from
    ///        the zero step with the equality rows held and no other row or bound named, in a fresh
    ///        region, or in the smaller one after a rejected step. "Optimal" claims the first
    ///        order, and no answer takes it back. Only a feasible point with a lower objective,
    ///        once reached, is more than the end, and then the status is that of the rest of the
    ///        solve.
    ///
    ///        kDiagonalNotAsked, without a solve, where the entries of the Hessian show that it is
    ///        convex (hessian_is_nonneg_diagonal: diagonal, none negative) and no inequality
    ///        multiplier is negative, so that the multipliers it belongs to are the ones returned.
    ///
    ///        kGoesOn if the step falls by more than the first-order residuals of the point can
    ///        explain (curvature_excess), which only negative curvature can give, and by more than
    ///        the rounding of the objective: `mj` then holds the step as an ordinary answer, the
    ///        end is kept in `st.end_check`, and the step is judged like any other. After an
    ///        earlier end was left, only from one that is lower by a share of the fall promised
    ///        there (may_leave_again), so the solve cannot go round.
    ///
    ///        Any other word ends the solve; `st` and `mj` are then as before but for the work.
    detail::EndWord ask_at_end(SolveState &st, MajorState &mj, const AssemblyEvalSeam &seam);
    /// @brief The end at hand, into `st.end_check.here`, before the check touches the solve's
    /// state.
    void keep_end(SolveState &st, const MajorState &mj) const;
    /// @brief A kept end back into the solve's state, whole; counters and history stay.
    void put_back_end(SolveState &st, MajorState &mj, KeptEnd &&end);
    /// @brief How far the feasibility tolerance can move the objective at a point with these
    ///        multipliers: the tolerance times their sum, in the units in which the solve has f.
    double feasibility_moves_f(const SolveState &st, const Vec &lambda_e, const Vec &lambda_i,
                               const Vec &z) const;

    /// @brief The subproblem at the current iterate under SqpHessianMode::kLbfgsDamped:
    ///        no eval_hess; H = sigma I on the structural block, the rest of B
    ///        entering through the lift. Engages the QN instance at the first call, with
    ///        sigma_0 = max(1, ||grad_x L||inf / Delta) on the structural block of @p kkt.
    QpProblem build_qn_subproblem(SolveState &st, const SqpKkt &kkt, AssemblyEvalSeam &seam);

    /// @brief Offers the step the major just committed to the QN window (accepted-only rule):
    ///        s = x_new - x_old, y = grad_x L(x_new, lambda+) - grad_x L(x_old, lambda+) with
    ///        lambda+ the committed multipliers. No-op under kExact.
    void qn_offer_committed_pair(SolveState &st, const Vec &x_old, const NlpEval &ev_old);

    /// @brief What ONE MAJOR decided, and the only thing that crosses back out of
    ///        `run_major`.
    ///
    /// Payload-free by construction: no solution, vector, evaluation, KKT record,
    /// objective, warm start or restoration flag travels in an outcome. The
    /// finish provenance is in the tag because the four terminal exits select
    /// different activity sources.
    enum class MajorOutcome {
        /// The major is over and the loop advances; every update it owns
        /// (a shrink, a re-seed, a restoration resume) is already done.
        kContinue,
        /// The step was accepted and its row is already emitted. The caller
        /// runs the growth evidence, the radius growth, the SOC or direct
        /// commit, the counters and the re-centred seed.
        kCommitAccepted,
        /// The non-finite-KKT exit, which assembled `st.record.out` by hand: the
        /// caller checks and MOVES it, bypassing `finish`.
        kFinishManual,
        /// The ordinary terminal exit -- kOptimal or kIterationLimit by
        /// `mj.converged` -- reporting the current iterate.
        kFinishCurrent,
        /// Budgeted mode's best-by-(h, f) iterate from `st.record.best`.
        kFinishBudgetBest,
        /// A QP failure with no retry left: this QP's status and activity.
        kFinishQpFailure,
        /// A restoration exit whose requester has no usable QP activity (the
        /// elastic ladder's answer is in the augmented variables), so the
        /// PRIOR SEED is the fallback.
        kFinishRestorationSeed,
        /// A restoration exit whose requester's QP is in the original
        /// variables and still describes x unless restoration moved it.
        kFinishRestorationQp,
    };

    /// @brief What the restoration phase decided.
    ///
    /// A TAG, and nothing else: the exit payload it wrote lives on
    /// `SolveState::restoration`, which is its one authoritative copy.
    enum class RestorationOutcome {
        /// A pre-run gate refused: no sub-solve ran.
        kRefused,
        /// The sub-solve reached a feasible enough point and the main loop
        /// resumes from it; every piece of solve state is already updated.
        kResumed,
        /// Every post-run terminal path, including the numerical-error one
        /// that adopts no point at all.
        kExited,
    };

    /// @brief What a restoration request site OFFERS as a start point.
    ///
    /// The point and, when the site has already measured it, its values-only
    /// bundle there. A null `values_ev` is the unmeasured route, the only arm
    /// that may query the model. Both are temporary borrows.
    struct RestorationCandidate {
        const Vec *x = nullptr;
        NlpEval *values_ev = nullptr;
        /// The full measurement at `x` (engine units) from which the phase goes on over every row:
        /// it starts there without comparing the violation with the entry's, and evaluates nothing.
        const NlpEval *continue_from = nullptr;
        /// With `continue_from` after an escape: an upper limit for the phase's initial radius.
        double radius_limit = std::numeric_limits<double>::infinity();
    };

    /// @brief The restoration phase.
    ///
    /// The requesting row is pushed by the caller, after this returns, at all
    /// four call sites: `row.restoration_seed_used` is set inside and must be in
    /// the row that is emitted.
    ///
    /// @param st     The solve-scope state.
    /// @param mj     This major's routing bundle.
    /// @param seam   The solve's evaluation seam.
    /// @param nlp_assembly The model assembly the sub-solve's NlpModel is built around.
    /// @param iter   This major's index.
    /// @param cand   The point to restore from, and its values-only bundle when
    ///               the site has already measured it.
    /// @param all_rows Restore every equality row even when the equality basis is reduced:
    ///               the call's own retry after a retained-rows phase left the full violation no
    ///               lower than at entry, or a dropped row violated. False at every request site.
    /// @return What the phase decided.
    RestorationOutcome
    enter_restoration(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                      NlpModelAssembly &nlp_assembly, Index iter,
                      RestorationCandidate cand = {nullptr, nullptr, nullptr,
                                                   std::numeric_limits<double>::infinity()},
                      bool all_rows = false);

    /// @brief One major: the KKT measurement of the iterate it starts at,
    ///        through to the history row it emits.
    ///
    /// The row is pushed before this returns, here or in the function that ended the
    /// major, so nothing the caller does precedes the push. The terminal check is the
    /// caller's.
    ///
    /// @param st           The solve-scope state.
    /// @param mj           This major's routing bundle.
    /// @param seam         The solve's evaluation seam.
    /// @param nlp_assembly       The model assembly.
    /// @param warm         The ingested warm start.
    /// @param budget The caller's work ceiling; both members 0 means none.
    /// @param iter         This major's index.
    /// @return What this major decided.
    MajorOutcome run_major(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                           NlpModelAssembly &nlp_assembly, const detail::SqpWarmState &warm,
                           const SolveBudget &budget, Index iter);

    /// The shared measures of the result, from a stash taken where the point was evaluated.
    void set_result_residuals(SqpResult &out, const DeclaredDiagnosticsStash &declared,
                              bool bound_prices_reformed);

    /// The phase's other outcome: the restored point is returned, or the entry point is put back.
    RestorationOutcome leave_phase_without_resume(SolveState &st, MajorState &mj,
                                                  AssemblyEvalSeam &seam,
                                                  NlpModelAssembly &nlp_assembly, Index iter,
                                                  RestorationPhase &ph);

    /// The point the phase starts at: &st.iterate.x or cand.x, so it lives as long as the caller's
    /// own; the bundle of a candidate that is taken goes into `resto_ev`.
    const Vec *pick_phase_start(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                const RestorationCandidate &cand, NlpEval &resto_ev);

    /// The refusals of a restoration request: the entry rule and the budget. Empty where it is
    /// serviced.
    std::optional<RestorationOutcome> check_restoration_allowed(SolveState &st,
                                                                const MajorState &mj, Index iter,
                                                                Index spent, bool all_rows);

    /// The first model evaluation, and the fall back to a cold start where the seeded prices
    /// refuse.
    void evaluate_start(SolveState &st, AssemblyEvalSeam &seam, const Vec &x0, bool warm_ingest);

    /// Takes the point, the multipliers, the seed and the radius from `warm`, or from x0.
    bool ingest_warm_point(SolveState &st, AssemblyEvalSeam &seam, const Vec &x0,
                           const detail::SqpWarmState &warm, const Vec &warm_point);

    /// Whether the subproblem's structure at the warm point is the one `warm` was made under.
    bool warm_structure_matches(SolveState &st, AssemblyEvalSeam &seam,
                                const detail::SqpWarmState &warm, const Vec &warm_point);

    /// The start level that `warm` earns, and the point it would be taken at.
    void resolve_start_level(SolveState &st, AssemblyEvalSeam &seam, const Vec &x0,
                             const detail::SqpWarmState &warm, Vec &warm_point);

    /// The warm-start ingest gate: the point this solve may stand on `warm` -- a ceiling above
    /// kCold, dimensions that fit this problem, and finite ingested vectors.
    bool warm_ingest_allowed(const detail::SqpWarmState &warm, const AssemblyEvalSeam &seam) const;

    /// The exit after a restoration that ends the solve.
    SqpResult end_after_restoration(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                    Index iter, MajorOutcome outcome);

    /// Where an optimal end is kept and the solve ends without a lower point: the exit there. Empty
    /// where none is kept, where the solve goes on, or where this end is the better one.
    std::optional<SqpResult> end_at_kept_point(SolveState &st, MajorState &mj,
                                               AssemblyEvalSeam &seam, Index iter,
                                               MajorOutcome outcome);

    /// The exit at the best iterate, at a limit.
    SqpResult end_at_best_point(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam, Index iter);

    /// The exit at a point where the model has no finite values (end_major_at_nonfinite_point has
    /// set the result).
    SqpResult end_at_nonfinite_point(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                     Index iter);

    /// The exit on a subproblem without a usable answer.
    SqpResult end_on_qp_failure(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam, Index iter);

    /// The exit at the current iterate, converged or not.
    SqpResult end_at_current_point(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                   Index iter);

    /// Takes the accepted step: radius, iterate, multipliers, quasi-Newton pair and seed.
    void commit_step(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam);

    /// A stop latched after the row of an accepted step: the exit at x_k, the step not taken. Empty
    /// where no stop is latched.
    std::optional<SqpResult> end_after_commit_stop(SolveState &st, MajorState &mj,
                                                   AssemblyEvalSeam &seam,
                                                   const SolveBudget &budget, Index iter);

    /// Records what is said of a kept end that is not returned.
    void record_optimum_not_returned(SolveState &st);

    /// The kept end is the answer.
    SqpResult finish_kept(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam, Index iter);

    /// The exit at the point at hand.
    SqpResult finish_here(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                          SolveStatus status);

    /// Whether a solve that ends with `status`, without an answer, returns the best point it has
    /// seen and not its last one. Every such end asks here.
    bool returns_best_point(const SolveState &st, const MajorState &mj, SolveStatus status) const;

    /// Clears the bound prices of an exit that cleared the row multipliers, in the warm start too.
    void clear_bound_prices(SqpResult &finished);

    /// The exit at the best iterate the tracker holds.
    SqpResult finish_best(SolveState &st, const MajorState &mj, AssemblyEvalSeam &seam,
                          SolveStatus status, bool may_seed = true);

    /// Throws where the major the solve leaves from did not push exactly one history row.
    void check_major_pushed_once(const RecordState &record, Index at_major);

    /// The verdict on the trial: the funnel, the restoration request and the second-order
    /// correction.
    TrialJudgement judge_step(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam, Index iter,
                              const QpAnswerRoute &route, bool zero_step, bool elastic_zero_passes);

    /// A zero step that ends the major before the step is judged.
    std::optional<MajorOutcome> end_major_if_zero_step_is_final(SolveState &st, MajorState &mj,
                                                                AssemblyEvalSeam &seam,
                                                                const QpAnswerRoute &route,
                                                                bool zero_step,
                                                                bool elastic_zero_passes);

    /// An answer that is not to be taken as it is: its step offered as a trial, the elastic ladder,
    /// or the end of a failed subproblem.
    std::optional<MajorOutcome> route_failed_qp_answer(SolveState &st, MajorState &mj,
                                                       AssemblyEvalSeam &seam,
                                                       NlpModelAssembly &nlp_assembly, Index iter,
                                                       const std::optional<SqpMajorRow> &row_at_xk,
                                                       QpAnswerRoute &route);

    /// The guards on an answer said to be optimal, and the projected zero step.
    QpAnswerRoute screen_qp_answer(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam);

    /// Counts the solved subproblem, ends on a stop or the time limit, and retries a capped solve.
    std::optional<MajorOutcome>
    count_qp_work_and_check_stop(SolveState &st, MajorState &mj, Index iter,
                                 const QpSolveOverrides &overrides,
                                 const std::optional<SqpMajorRow> &row_at_xk);

    /// Gives the subproblem to the tier, the walk or the kernel, and notes the start level used.
    void dispatch_subproblem(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                             const detail::SqpWarmState &warm, Index iter, bool tr_shrink_retry,
                             const QpSolveOverrides &overrides, bool adaptive_mu_active);

    /// Builds or keeps the subproblem of this major; ends the major where the build is refused,
    /// stopped, or a kept end stands.
    std::optional<MajorOutcome> build_and_check_subproblem(SolveState &st, MajorState &mj,
                                                           AssemblyEvalSeam &seam, Index iter,
                                                           std::optional<SqpMajorRow> &row_at_xk);

    /// Evaluates the trial point and fills what the step acceptance reads.
    void measure_trial(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam);

    /// The trial point, inside the variables' bounds; whether an elastic zero step passes the end
    /// test.
    bool place_trial_point(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                           QpAnswerRoute &route);

#ifdef HVEN_TESTING
    /// Test builds only: the failures and steps that a test puts in place of an answer.
    void forge_qp_answer_for_tests(SolveState &st, MajorState &mj, QpAnswerRoute &route);
#endif

    /// Whether the point that refuted the carried rows lies lower over every row too.
    bool violation_is_lower_over_every_row(AssemblyEvalSeam &seam, NlpModelAssembly &nlp_assembly,
                                           const RestorationPhase &ph, SqpCounters &c,
                                           detail::SecondOrderCheckResult &so);

    /// One second-order check, over every row or over the rows that the phase carried.
    detail::SecondOrderCheckResult run_second_order_check(SolveState &st, AssemblyEvalSeam &seam,
                                                          NlpModelAssembly &nlp_assembly,
                                                          const RestorationPhase &ph,
                                                          SqpCounters &c, bool exact_hessian,
                                                          bool every_row);

    /// The status and the reason of a restoration that ends the solve.
    void decide_restoration_status(SolveState &st, AssemblyEvalSeam &seam,
                                   NlpModelAssembly &nlp_assembly, RestorationPhase &ph);

    /// The solve goes on from the restored point.
    RestorationOutcome resume_at_restored_point(SolveState &st, Index iter, RestorationPhase &ph,
                                                bool reduction_resume);

    /// Runs the phase once more, over every row.
    RestorationOutcome run_over_every_row(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                          NlpModelAssembly &nlp_assembly, Index iter,
                                          RestorationPhase &ph, bool better_than_entry);

    /// The second-order check where the phase would claim infeasibility, and the escapes from it.
    void check_restored_point(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                              NlpModelAssembly &nlp_assembly, Index iter, RestorationPhase &ph);

    /// The restart on the regularized model where the first sub-solve met a failed subproblem.
    void restart_regularized(SolveState &st, NlpModelAssembly &nlp_assembly, RestorationPhase &ph);

    /// The options of the phase's sub-solves.
    void set_phase_options(SolveState &st, NlpModelAssembly &nlp_assembly,
                           const RestorationCandidate &cand, Index spent, RestorationPhase &ph);

    /// The exit at a point that cannot be used.
    RestorationOutcome leave_unusable_point(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                            RestorationPhase &ph, Index iter);

    /// Reports the least point if it is below the entry point and below @p miss.
    bool adopt_least_point(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                           RestorationPhase &ph, double miss);

    /// Measures the least point, once.
    void measure_least_point(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                             RestorationPhase &ph);

    /// Puts the entry point back and marks the exit.
    void go_back_to_entry_point(SolveState &st, MajorState &mj, const RestorationPhase &ph);

    /// The violation of the rows that the phase priced, in the larger of the two readings.
    double feasibility_over_retained_rows(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                          const RestorationPhase &ph, const Vec &lambda_e,
                                          const Vec &x, const NlpEval &ev, const SqpKkt &kkt);

    /// The prices, the point and its measurement that the last sub-solve handed back.
    RestoredPointReading read_phase(SolveState &st, AssemblyEvalSeam &seam,
                                    const RestorationPhase &ph);

    /// One sub-solve of the phase on @p wrapper, with @p max_iter majors of the budget.
    SqpResult run_phase(SolveState &st, NlpModelAssembly &nlp_assembly, RestorationPhase &ph,
                        const RestorationModel &wrapper, int max_iter, bool stop_on_qp_failure);

    /// The largest violation of a row that the phase did not carry, in the caller's units.
    double largest_violation_of_dropped_rows(
        SolveState &st, AssemblyEvalSeam &seam,
        const std::optional<detail::EqualityRowSubsetModel> &resto_rows, const NlpEval &ev);

    /// What speaks against the word "infeasible" at a restored point.
    detail::InfeasibleExitFault fault_of_infeasible_claim(SolveState &st, AssemblyEvalSeam &seam,
                                                          const Vec &x, const NlpEval &ev,
                                                          const Vec &lambda_e, const Vec &lambda_i,
                                                          const Vec &z);

    /// The same with the curvature of the priced rows.
    bool may_be_rounding(RecordState &record, AssemblyEvalSeam &seam,
                         NlpModelAssembly &nlp_assembly, bool &model_unevaluated, const Vec &x,
                         const NlpEval &ev, const Vec &lambda_e, const Vec &lambda_i);

    /// relative_end_test.h at a restored point, in the caller's row units.
    detail::RelativeEndTest test_violation_stationarity(AssemblyEvalSeam &seam, const Vec &x,
                                                        const NlpEval &ev, const Vec &lambda_e,
                                                        const Vec &lambda_i,
                                                        const SpMatRM *W = nullptr);

    /// The feasibility of a restored point in the solver's and the caller's units.
    detail::FeasibilityGates feasibility_at(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                            const Vec &x, const NlpEval &ev, const SqpKkt &kkt);

    /// The restoration exit's verdict, reason and detail, set together.
    void set_restoration_exit(RestorationState &restoration, SolveStatus status, StopReason reason,
                              std::string detail = {});

    /// Adds the work of a restoration phase to the solve's counters.
    void fold_phase(RecordState &record, const SqpResult &phase, const RestorationModel &wrapper);

    /// Closes the entry into a restoration in the trace.
    void emit_restoration_exit(RestorationState &restoration, Index iter, const char *exit_s,
                               std::optional<double> violation);

    /// A rejected step: a smaller radius, or what follows at the floor.
    MajorOutcome shrink_or_restore_after_rejection(SolveState &st, MajorState &mj,
                                                   AssemblyEvalSeam &seam,
                                                   NlpModelAssembly &nlp_assembly, Index iter,
                                                   StepVerdict verdict,
                                                   detail::RejectCause reject_cause);

    /// The second-order correction of a rejected step.
    void try_second_order_correction(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                     Index iter, const QpAnswerRoute &route, StepVerdict &verdict);

    /// What follows a subproblem that no engine answered: the retry ladder, a restoration, the end.
    MajorOutcome retry_or_end_after_qp_failure(SolveState &st, MajorState &mj,
                                               AssemblyEvalSeam &seam,
                                               NlpModelAssembly &nlp_assembly, Index iter,
                                               QpAnswerRoute &route);

    /// Why a failure of the walk enters the elastic ladder without a proof of infeasibility, or
    /// that it does not (sqp_elastic_ladder.cpp). Only reads.
    ElasticReasonsWithoutProof elastic_reasons_without_proof(const SolveState &st,
                                                             const MajorState &mj,
                                                             const AssemblyEvalSeam &seam,
                                                             bool retryable, bool rung_left) const;
    /// Why the elastic ladder is entered for the answer of this iteration, or that it is not
    /// (sqp_elastic_ladder.cpp). Only reads.
    static std::optional<SqpElasticEntry> elastic_entry_reason(const MajorState &mj,
                                                               const QpAnswerRoute &route);

    /// What the iteration does after a subproblem without a usable answer.
    enum class AfterFailure {
        kRetry,   ///< The retry is prepared and the row pushed: the next iteration solves it.
        kEnd,     ///< The solve ends with this failure; the caller pushes the row.
        kRestore, ///< No retry is left: the caller asks for a restoration, then pushes the row.
    };

    /// Retries a failed subproblem, or says what follows where no retry is left. `failure_s` is
    /// count_qp_failure's name of the failure.
    AfterFailure retry_failed_subproblem(SolveState &st, MajorState &mj,
                                         const AssemblyEvalSeam &seam, Index iter,
                                         const char *failure_s, const QpAnswerRoute &route);

    /// The same after an elastic ladder without an answer.
    AfterFailure retry_or_end_after_elastic_ladder(SolveState &st, MajorState &mj,
                                                   const AssemblyEvalSeam &seam, Index iter);

    /// Solves the elastic problem in place of a subproblem without an answer.
    std::optional<MajorOutcome>
    answer_by_elastic_ladder(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                             NlpModelAssembly &nlp_assembly, Index iter,
                             const std::optional<SqpMajorRow> &row_at_xk, QpAnswerRoute &route,
                             SqpElasticEntry entry);

    /// Which failed subproblems go to the elastic ladder.
    void choose_failure_route(SolveState &st, MajorState &mj, const AssemblyEvalSeam &seam,
                              QpAnswerRoute &route);

    /// An optimal step that the variables' bounds project to zero: committed, kept or refused.
    void read_projected_zero_step(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                  QpAnswerRoute &route);

    /// One more walk where the first one ended at its iteration limit.
    void retry_at_iteration_limit(SolveState &st, MajorState &mj, Index iter,
                                  const QpSolveOverrides &overrides);

    /// The subproblem has been asked before with the same answer: an exit, or once more with
    /// nothing kept.
    std::optional<MajorOutcome> handle_repeated_subproblem(SolveState &st, MajorState &mj,
                                                           AssemblyEvalSeam &seam);

    /// The settings of this major's subproblem; whether its dual regularization is the adaptive
    /// one.
    bool set_qp_overrides(SolveState &st, MajorState &mj, Index iter, QpSolveOverrides &overrides);

    /// The exits where no engine can be handed the subproblem.
    std::optional<MajorOutcome> check_subproblem_data(SolveState &st, MajorState &mj,
                                                      AssemblyEvalSeam &seam, Index iter,
                                                      std::optional<SqpMajorRow> &row_at_xk);

    /// Builds this major's subproblem at the current iterate and reduces it with the retained
    /// equality basis; `place` names this build for the inner boundary.
    void build_major_subproblem(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                detail::InnerPlace place);

    /// Builds the subproblem where the iterate has moved.
    std::optional<MajorOutcome> refresh_subproblem(SolveState &st, MajorState &mj,
                                                   AssemblyEvalSeam &seam, Index iter);

    /// The exit of a major at the convergence test, at a limit or at a stop.
    std::optional<MajorOutcome> exit_at_test_or_limit(SolveState &st, MajorState &mj,
                                                      AssemblyEvalSeam &seam, Index iter,
                                                      const SolveBudget &budget);

    /// The convergence test, in the solver's units and in the caller's (`mj.converged`).
    void test_convergence(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam, Index iter);

    /// Keeps the best iterate, and the least violation of a restoration phase.
    void track_best(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam);

    /// The watch over the full steps of a warm start.
    void leave_full_step_mode_if_stalled(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam);

    /// Starts the step acceptance at the first point that could be measured.
    void start_globalization(SolveState &st, MajorState &mj, const detail::SqpWarmState &warm);

    /// The exit at a point where the model has no finite values.
    MajorOutcome end_major_at_nonfinite_point(SolveState &st, MajorState &mj,
                                              AssemblyEvalSeam &seam, Index iter);

    /// Offers the step of a failed subproblem as a trial; true where it was accepted.
    bool offer_failure_step(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                            QpAnswerRoute &route);

    /// Counts how the active set of the major's answer differs from the one before.
    void count_active_set_changes(SolveState &st, MajorState &mj);

    /// Writes the major's answer into its row.
    void write_qp_answer_to_row(SolveState &st, MajorState &mj, const QpAnswerRoute &route);

    /// Sends the message of a failed subproblem.
    void emit_qp_failure(SolveState &st, Index iter, const char *failure_s, bool ends_solve);

    /// Counts a failed subproblem that ends an attempt and names it; null where it did not fail.
    const char *count_qp_failure(RecordState &record, const MajorState &mj);

    /// Takes a rung of the retry ladder: what it changes in the next solve, and the seed it leaves.
    void take_rung(SolveState &st, MajorState &mj, const AssemblyEvalSeam &seam, Index iter,
                   RetryRung rung);

    /// The next rung of the retry ladder, read and not taken.
    RetryRung next_rung(SolveState &st, MajorState &mj);

    /// The kept end stands: the solve ends there.
    MajorOutcome end_major_at_optimal_end(SolveState &st, MajorState &mj, detail::EndWord word);

    /// Ends the solve at x_k where its subproblem was given up on a stop or on the time limit.
    MajorOutcome end_major_on_stopped_qp(SolveState &st, MajorState &mj, Index iter,
                                         const std::optional<SqpMajorRow> &row_at_xk, bool counted,
                                         bool time = false);

    /// After a solved subproblem or ladder: the exit where a stop or the time limit cut it short.
    /// `row_at_xk` is the row of this major before its subproblem.
    std::optional<MajorOutcome>
    end_major_if_stopped_in_qp(SolveState &st, MajorState &mj, Index iter,
                               const std::optional<SqpMajorRow> &row_at_xk);

    /// The exit where the same subproblem came up again after nothing was kept for it.
    MajorOutcome end_major_on_repeated_subproblem(SolveState &st, MajorState &mj,
                                                  const AssemblyEvalSeam &seam);

    /// The exit of a major that a stop ended.
    MajorOutcome end_major_on_stop(SolveState &st, MajorState &mj, bool token);

    /// Notes for a kept end whether the solve has seen a point below it.
    void mark_lower_feasible_point(SolveState &st, MajorState &mj);

    /// Takes the last step back after the fact, where the model has no finite derivatives; false
    /// where there is no step to take back.
    bool roll_back_nonfinite_step(SolveState &st, MajorState &mj, Index iter,
                                  const std::string *cause = nullptr, bool model_failed = true);

    /// Ends a major that asked for a restoration.
    MajorOutcome end_major_after_restoration(SolveState &st, MajorState &mj,
                                             RestorationOutcome outcome, MajorOutcome refused);

    /// Ends the solve with one more row for the attempt that ended it.
    MajorOutcome record_final_attempt(SolveState &st, MajorState &mj, MajorOutcome outcome);

    /// The equality rows of the QPs changed: every warm state in their coordinates is dropped.
    void drop_row_coordinate_carries(SolveState &state);

    /// The iterate in the caller's units.
    PointInCallerUnits caller_point(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam,
                                    bool want_diagnostics, bool want_rows = false,
                                    bool swept = false,
                                    const detail::DeclaredDiagnostics *carried = nullptr);

    /// Takes what the row and the event of this major report of the iterate.
    void measure_iterate(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam);

    /// Adds one row, in the caller's units, to the history, and sends its trace line and event. The
    /// only way a row reaches the history.
    void push_history(SolveState &st, MajorState &mj, SqpMajorRow exported);

    /// @brief The reason a kInterrupted exit reports:
    ///        StopReason::kStopRequested when the stop token ended @p mj,
    ///        kCallbackStop when a latched callback stop did.
    static StopReason interrupt_reason(const MajorState &mj) noexcept;

    /// @brief The words that follow a kInterrupted exit's label:
    ///        empty, except when the stop landed inside the restoration phase
    ///        and the exit returned the point restoration was entered from.
    static std::string interrupt_detail(const RestorationState &restoration);

    /// @brief Builds ONE IterationEvent from the row being pushed and hands it
    ///        to the installed per-iteration callback.
    ///
    /// CALLED FROM `push_history` AND NOWHERE ELSE, which is what the
    /// `events_fired == rows_pushed` identity there checks.
    ///
    /// EVERYTHING IT HANDS OUT IS IN CALLER UNITS. `exported` arrives already
    /// mapped; the three price blocks and the Lagrangian gradient behind the
    /// four shared diagnostics are mapped HERE, by problem_scaling.h's
    /// engine->caller multiplier map -- `lambda * s_row / sf`, `z / sf`,
    /// `grad_lag / sf`, `c / s_row` -- so the event describes the problem the
    /// caller posed, with the multipliers and z under the scaling
    /// map applied.
    ///
    /// IT EVALUATES NOTHING, and it must not: an evaluation here would move
    /// `evals_full` on every row of every solve with a callback attached, which
    /// is exactly the identity the corpus leg's callback-attached run proves.
    /// On a SCALED solve that makes the event's four diagnostics the engine's
    /// own measurement MAPPED BACK, where `finish` re-measures the returned
    /// point unscaled; the two agree to floating-point rounding rather than
    /// bitwise, and the result's is the one the contract states.
    ///
    /// The four vector views the callback sees alias LOCALS of this function.
    ///
    /// EVERY VECTOR AND EVERY DIAGNOSTIC COMES FROM THE ROW'S OWN SNAPSHOT.
    /// `measure_iterate` takes the WHOLE measurement the event
    /// needs -- the point, the three price blocks in caller units and the four
    /// declared diagnostics -- at the moment the row is measured, and this
    /// function reads nothing else. Some rows are pushed after an
    /// `enter_restoration` that has ALREADY replaced `st.iterate.x` and, on the resumed
    /// route, `st.iterate.ev`; reading either live there produced an event whose point
    /// and constraint residuals were the RESTORED iterate's while its `f`,
    /// `stationarity`, `step_norm` and prices were the stalled row's -- one
    /// event describing two points.
    ///
    /// @param st        The solve state; its latch and event count are written.
    /// @param exported  The row being pushed, already in caller units.
    /// @param mj        The major, for the snapshot taken at measure time.
    /// `record` is the row's IterationRecord (make_sqp_iteration_record): the event's step
    /// member and `sqp` block are its own.
    void fire_iteration_event(SolveState &st, const SqpMajorRow &exported, const MajorState &mj,
                              const IterationRecord &record);

    /// @brief Invokes the installed callback with the in-flight guard held.
    ///
    /// THE ONE PLACE THE CALLABLE IS CALLED, so that set_iteration_callback()
    /// and clear_iteration_callback() called from INSIDE it can be deferred to
    /// the statement after it returns rather than destroying the callable
    /// during its own invocation. Used by
    /// fire_iteration_event and by the restoration forwarder alike.
    CallbackAction invoke_iteration_callback(const IterationEvent &event);

    /// @brief Applies a set/clear deferred by invoke_iteration_callback.
    ///
    /// Called at the statement after the callback returns, and again at every
    /// solve entry -- the second is what catches a deferral left standing by a
    /// callback that departed by throwing.
    /// Applies a parked callback if this is the safe point it belongs to.
    /// @param at_solve_entry True at a public entry, which applies every parked
    ///        value; false after a callback invocation returns, which applies
    ///        only what that invocation itself parked.
    void apply_pending_iteration_callback(bool at_solve_entry = false);

    // THE ABSENT-BOUND THRESHOLD AT AN ASSEMBLY ENTRY: an assembly reads its box
    // once, under the threshold it was laid with, so an assembly laid under another
    // threshold than this solve's common.infinite_bound is refused by name (the
    // model-taking overloads lay theirs under it). Records the solve's count of
    // declared values read as absent, for the sqp.solve.begin event.
    void adopt_assembly_threshold(const NlpModelAssembly &nlp_assembly);

    // --- The clock the delegating public overloads carry ---
    // ONE ENTRY POINT OWNS THE CLOCK AND THE DELEGATES RECEIVE IT. A
    // model-taking overload lays an assembly -- real work, inside the boundary
    // SqpResult::wall_seconds states -- and then delegates; before this, the
    // assembly-taking overload it delegated to overwrote `entry_time_` with its
    // own later stamp, so every IterationEvent::elapsed_seconds omitted the
    // assembly lay. These three carry the outer stamp down: `outer_entry` is
    // std::nullopt at an assembly-taking public entry (which then takes its own,
    // after its own refusals, exactly where it always did) and holds the
    // model-taking entry's stamp otherwise.
    SqpResult solve_from_entry(NlpModelAssembly &nlp_assembly, const Vec &x0, SolveBudget budget,
                               std::optional<std::chrono::steady_clock::time_point> outer_entry);
    SqpResult solve_from_entry(NlpModelAssembly &nlp_assembly, const Vec &x0,
                               const detail::SqpWarmState &warm, SolveBudget budget,
                               std::optional<std::chrono::steady_clock::time_point> outer_entry);
    SqpResult solve_from_entry(NlpModelAssembly &nlp_assembly, const Vec &x0, const WarmStart &warm,
                               SolveBudget budget,
                               std::optional<std::chrono::steady_clock::time_point> outer_entry);
    // What the three have in common, from the clock's start on. make_warm(seam) gives the warm
    // state once the seam is laid.
    template <class MakeWarm>
    SqpResult solve_at_entry(NlpModelAssembly &nlp_assembly, const Vec &x0, SolveBudget budget,
                             std::optional<std::chrono::steady_clock::time_point> outer_entry,
                             const MakeWarm &make_warm);

    // THE ONE FRAME EVERY MODEL-TAKING PUBLIC solve() OVERLOAD RUNS IN: the box check, the shared
    // clock opened before the assembly lay, the lay itself, the forwarded solve_from_entry, and the
    // wall time measured to that entry's own boundary. Its own arguments are the overload's own,
    // less the assembly and the stamp, which the frame supplies.
    template <class... Rest> SqpResult solve_on_model(const NlpModel &model, Rest &&...rest);

    // Reached only after the one-shot retry has been spent, and never with
    // kInfeasible (the elastic tier consumes that status upstream). Never
    // SolveStatus::kInfeasible, which only the infeasible exit of restoration says.
    static SolveStatus map_status(QpStatus qp_status);

    /// This driver's bounds for an inexact QP answer (qp_inexact_acceptance.h),
    /// from its QP engine's options and its own tolerances.
    detail::QpInexactBounds inexact_bounds() const noexcept {
        detail::QpInexactBounds b = detail::qp_inexact_bounds(
            opts_.qp, opts_.common.feasibility_tol, opts_.common.optimality_tol);
        if (const detail::DualSignUnits *u = dual_sign_units()) {
            b.caller_units = true;
            b.units = *u;
        }
        return b;
    }

    /// The bounds for an answer of main_kernel() -- to a main subproblem, a second-order
    /// correction or the check at an optimal end: it is a step
    /// (QpInexactBounds::step_only), in a restoration phase too. A phase can end on its
    /// multipliers: the tests of "infeasible" read them and the point, not where they come from.
    detail::QpInexactBounds main_kernel_bounds() const noexcept {
        detail::QpInexactBounds b = inexact_bounds();
        b.step_only = true;
        return b;
    }
    /// The options of a kernel: opts_.qp and not those of `engine_`. With a damped quasi-Newton
    /// Hessian the matrix is positive definite in exact arithmetic (with lbfgs_nonlinear_only:
    /// positive semidefinite, zero on the other variables); rounding can take it to the boundary.
    /// A request declares it convex only where QnLiftBridge::declares_convex_hessian() agrees, in
    /// a restoration phase too: the phase has a damped matrix of its own. The compact form asks a
    /// margin (LbfgsDamped); the full matrix has none, only a passed Cholesky, which can pass a
    /// matrix that is indefinite by rounding. What is declared is never a proof. With exact
    /// second derivatives the caller's word is kept where H is the Hessian it speaks of, and not in
    /// a restoration phase, whose H is the curvature of the rows with multipliers of either sign.
    std::shared_ptr<detail::KernelQpAdapter> make_kernel_adapter() const;
    /// The caller's units for the dual-sign reading on a SCALED
    /// solve (row layer or column layer on), read off the solve's seam and its current engine
    /// evaluation; null on an unscaled solve, whose engine units ARE the caller's (that path is
    /// untouched). The pointers live for the solve (solve_impl_body sets and clears the two
    /// sources).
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

    // The two halves of the shrink rule, kept as one pair so the floor test and
    // the shrink itself can never disagree about what the next radius is. A +inf
    // radius does NOT hit the floor -- its next value is trust_region_max.
    // The floor exit's two conjuncts at the current iterate.
    bool trust_region_floor_exit(const MajorState &mj, double f, double pred) const;
    // The top-level driver's QP failed at a feasible iterate (never on the
    // restoration sub-driver, whose nested request is refused anyway).
    bool subproblem_failure_at_feasible_point(const MajorState &mj) const;
    bool shrink_hits_floor(double delta) const {
        return std::isfinite(delta) && delta * kTrShrinkFactor < opts_.trust_region_min;
    }
    double shrunk_radius(double delta) const {
        return std::isfinite(delta) ? delta * kTrShrinkFactor : opts_.trust_region_max;
    }

    // The radius the main loop resumes at after a restoration (on the kernel alone it
    // goes on with the phase's, see kResumedRadiusFloor), and the floor under
    // the radius the restoration phase itself is given: a fraction of the caller's
    // own starting radius, +inf resolved to trust_region_max, never below the floor.
    double restoration_restart_radius() const;

    // The radius a rejection leaves, from the radius `delta` the rejected step was taken under
    // and that step's ||d||inf: under sqp.trust_region_shrink_to_step min(delta, step_inf)
    // shrunk (KLV Sec. 2.3.1), otherwise shrunk_radius(delta). A non-finite `delta` or
    // `step_inf` takes shrunk_radius(delta).
    double rejected_radius(double delta, double step_inf) const;
    // min(delta, step_inf) shrunk, whatever the key says; shrunk_radius(delta) if step_inf is not
    // finite. For a step that its own subproblem refuses: halving a radius that did not bind it
    // would give it again.
    double radius_below_step(double delta, double step_inf) const;

    // The radius floor, read on the radius a rejection would leave: true iff `delta` is finite
    // and rejected_radius(delta, step_inf) < trust_region_min. Off the key it is
    // shrink_hits_floor(delta).
    bool rejection_hits_floor(double delta, double step_inf) const;

    // The SSN engine, constructed on first use. `opts_.qp` is the SAME QpOptions
    // the walk was constructed with, so the two kernels are regularized
    // identically by construction.
    SsnEngine &ssn_engine();

    // The SsnOptions ONE subproblem is solved under. `fb_tol` tracks the tighter
    // of the driver's own kkt_tol and feas_tol, through `ssn_fb_tol_for`; every
    // other field is ssn_engine.h's own default. `prox_sigma_init` is the one
    // field this driver sets, and only on the first subproblem of a solve that
    // ingested a proximal carry (sqp_warm_state.h's `prox_sigma`).
    SsnOptions ssn_options(double prox_sigma_init) const;

    // The interior-point tier's engine, constructed on first use, on
    // `ssn_engine_`'s discipline. `opts_.qp` is the SAME QpOptions the walk and
    // the SSN tier were constructed with, so all three kernels read one
    // tolerance pair and one regularization pair.
    IpqpEngine &ipqp_engine();
    // THE ELASTIC RUNG'S OWN TIER ENGINE, constructed on first use and
    // only under `elastic_rung_engine == kTier`. A SECOND INSTANCE, not
    // `ipqp_engine()`, and the two reasons are the whole design:
    //
    // (1) A9. The elastic problem's pattern differs from the primary's in
    //     dimension (`n + ns` columns), so sharing one instance would relay the
    //     layout on entry to a rung AND relay it back on the next major's
    //     primary solve -- two symbolic analyses per activation, and the pin's
    //     "exactly one of {analyze, verify} per tier entry" broken by
    //     construction. On its own instance the elastic analysis is the elastic
    //     engine's, and the primary tier's hoist is untouched.
    // (2) The cross-major carry. `IpqpEngine`'s `carry_` is committed at the end
    //     of every solve that produced a finite iterate, so an elastic solve on
    //     the shared instance would overwrite the primary's carry at the wrong
    //     dimension, and the dispatch's size check would then drop it cold.
    //
    // ITS `QpOptions` CARRY `tr_radius = +inf`, deliberately and not as a
    // default: the tier RESOLVES the `+inf` QpSolveOverrides sentinel to its own
    // `opts.tr_radius` and then windows EVERY column, slacks included -- which
    // the walk rung is immune to by construction (it passes a default override
    // precisely so the slacks are not capped) and a tier rung is not. The
    // driver has already folded this major's radius into the elastic box, so a
    // second window here would cap the slack columns a second time and could
    // cut off the relaxation's feasible-by-construction witness point.
    IpqpEngine &elastic_ipqp_engine();

    // The toggle, resolved: `nullptr` at kWalk (and nothing constructed), the
    // elastic tier engine at kTier. Both of the ladder's call sites go through
    // this, so one reading of `elastic_rung_engine` serves the kIpqp arm's
    // certified fallback and the walk route's own kInfeasible consumer alike.
    IpqpEngine *elastic_rung_tier();

    // THE CAP-RETRY'S OWN WALK ENGINE, constructed on first use and
    // only under `qp_iteration_limit_retry`, and A SECOND QpEngine INSTANCE for one reason:
    // `QpOptions::max_iterations` is read from the engine's OWN options copy, fixed at
    // its construction, and `QpSolveOverrides` carries no per-solve cap. So the
    // only way to re-solve a capped subproblem at a raised cap without inventing
    // a new entry point is an engine whose options say so -- exactly the
    // construction `elastic_ipqp_engine()` uses for its own one changed field.
    // Every OTHER field is `opts_.qp` verbatim, so the retry reads the same
    // tolerance pair and the same regularization pair as the solve it is
    // retrying, and it runs the ordinary 3-argument warm `solve()` -- no new
    // engine seam, no new overload.
    //
    // `cap` IS THE ABSOLUTE CAP THE RETRY IS GIVEN (a positive value, which
    // `QpOptions::max_iterations`'s own precedence rule makes win outright over the
    // size-derived sentinel). The instance is rebuilt if a later retry asks for
    // a different one; within a solve it never does, because the derivation
    // reads dimensions that do not change between majors.
    //
    // AT THE SHIPPED DEFAULT (`qp_iteration_limit_retry == false`) THIS IS NEVER CALLED and
    // nothing is constructed -- no second backend session, exactly as the
    // elastic rung's toggle promises at ITS default.
    QpEngine &cap_retry_engine(Index cap);
    // The retry ladder's R3 engine, built on first use.
    QpEngine &algebra_retry_engine();

    // The IpqpOptions ONE subproblem is solved under: forwarded, not derived,
    // with one exception. `ipqp_hoist_symbolic` is forced false for one entry
    // when the model's structure epoch has moved since the analysis the engine
    // holds -- a narrowing, never a widening; a caller who set the kill switch
    // false keeps it false on every entry.
    IpqpOptions ipqp_options(bool structure_epoch_moved) const;

    /// @brief Routes one subproblem to the SSN tier, warm-graded from a
    ///        finished IPQP solve.
    /// @param qp       the subproblem.
    /// @param ires     the tier's result, the warm grade's source.
    /// @param delta    this trial's trust-region radius.
    /// @param ssn_prox_ingested the solve's one-shot proximal carry, CONSUMED
    ///        (set to 0) whether or not the ladder used it.
    /// @param ssn_budget_charge the probe budget's SSN accumulator, charged.
    /// @param counters the solve's running counters, updated.
    /// @param qs       written with the SSN's step iff one was usable.
    /// @param qn       the quasi-Newton lift (SqpHessianMode::kLbfgsDamped), or nullptr.
    /// @return true iff the walk owns this subproblem after all (the SSN exit
    ///         was not usable), i.e. `walk_owns_this_qp`.
    bool route_through_ssn_warm_grade(const QpProblem &qp, const IpqpResult &ires, double delta,
                                      double &ssn_prox_ingested, Index &ssn_budget_charge,
                                      SqpCounters &counters, QpSolution &qs,
                                      const detail::EqualityBasis *eq_basis,
                                      detail::QnLiftBridge *qn);

    /// @brief Builds the SqpWarmState every exit of solve_impl attaches to
    ///        SqpResult::warm_start.
    ///
    /// @param seam              The solve's evaluation seam.
    /// @param activity          The best-known QpSolution whose activity still
    ///                          describes the point being returned, or nullptr.
    /// @param qp                The subproblem the activity belongs to.
    /// @param qp_built          False with a non-null `probe_ev`/`probe_x`
    ///                          hashes the structure a subproblem at the exit
    ///                          point would have. No model call.
    /// @param probe_ev          The probe evaluation, or nullptr to emit a cold
    ///                          object instead.
    /// @param probe_x           The point the probe is taken at.
    /// @param delta             The trust-region radius to record.
    /// @param dual_mu_eff       The effective dual regularization.
    /// @param primal_delta_eff  The effective primal regularization.
    /// @param strategy          The globalization strategy, read for its state.
    /// @param hot               The hot handle to carry, if any.
    ///
    /// CURVATURE SOURCE: the structure hashed is the laid Hessian pattern under kExact and the
    /// unlifted QN structure under kLbfgsDamped.
    ///
    /// @return The warm start to attach to `SqpResult::warm_start`.
    /// @see docs/notes/2026-09-header-prose-archive.md §sqp_solver.h
    detail::SqpWarmState make_warm_start(AssemblyEvalSeam &seam, const QpSolution *activity,
                                         const QpProblem &qp, bool qp_built,
                                         const NlpEval *probe_ev, const Vec *probe_x, double delta,
                                         double dual_mu_eff, double primal_delta_eff,
                                         const GlobalizationStrategy *strategy,
                                         std::shared_ptr<const HotState> hot);

    /// The QN structural block for a problem of @p n variables (phase_.qn_vars).
    Index qn_probe_struct(Index n) const {
        return phase_.qn_vars >= 0 ? std::min(phase_.qn_vars, n) : n;
    }

    /// The major loop's KKT measurement: evaluate_kkt at `feas_tol`, or at the per-variable
    /// tolerance `phase_.bound_tol` on the restoration sub-driver. That per-variable
    /// tolerance applies to this convergence measurement only: the QP-side seeds
    /// (crash_basis_seed, the elastic rung seeds) and qp_failure_is_retryable still read slacks
    /// at feas_tol by design -- they are seeds and retry tests the QP re-prices, not verdicts.
    SqpKkt measure_kkt(const AssemblyEvalSeam &seam, const NlpEval &ev, const Vec &x,
                       const Vec &lambda_e, const Vec &lambda_i) const;
    /// @brief The limits of the test of an optimal point where @p largest_price is the largest
    ///        multiplier, of a row or a bound, in the caller's units. common.optimality_tol without
    ///        sqp.relative_optimality_test and in a restoration phase.
    detail::OptimalityLimits optimality_limits(double largest_price) const noexcept;

    /// @brief Assembles the final SqpResult at an exit -- status, x,
    ///        multipliers, KKT record, f, warm start -- and maps every exported
    ///        quantity back to the caller's units when the solve ran scaled.
    /// @param seam The solve's evaluation seam; carries the installed factors.
    /// @param out      The partially assembled solution, consumed.
    /// @param status   The exit status to report.
    /// @param x        The iterate to report.
    /// @param lambda_e The equality multipliers to report.
    /// @param lambda_i The inequality multipliers to report.
    /// @param kkt      The KKT record to report.
    /// @param f        The objective value to report.
    /// @param warm     The warm start to attach, consumed.
    /// @param multipliers_are_caller_scale True only at the restoration exit that
    ///        adopts the sub-solve's own multipliers and bound prices, which are
    ///        already in the caller's units; every other exit leaves it false.
    /// @return The finished solution.
    /// @param stash The SHARED declared diagnostics of the point being
    ///              returned, taken where its evaluation was live. Never null;
    ///              a stash with `measured == false` is how an exit says the
    ///              point could not be measured, and the result then reports
    ///              NaN and empty blocks rather than zeros. On a SCALED solve
    ///              this is ignored in favour of the caller-scale
    ///              re-measurement `finish` already takes.
    SqpResult finish(const SolveState &st, AssemblyEvalSeam &seam, SqpResult out,
                     SolveStatus status, const Vec &x, const Vec &lambda_e, const Vec &lambda_i,
                     const SqpKkt &kkt, double f, detail::SqpWarmState warm,
                     const DeclaredDiagnosticsStash &stash,
                     bool multipliers_are_caller_scale = false);

    /// @brief Computes this solve's scaling factors and installs them on @p seam,
    ///        or leaves the seam unscaled when `opts_.row_scaling` is false.
    ///
    /// Called after solve_impl's argument validation and before the major loop,
    /// so a mis-sized or non-finite x0 is still refused as it always was. Costs
    /// one extra model evaluation, and only when the toggle is on. A kSeeded
    /// ingest that the seeded dual clamp degrades to kCold spends it twice: the
    /// factors are read again at x0.
    ///
    /// @param seam The solve's evaluation seam, unscaled on entry.
    /// @param x0   The point the factors are read at: the one the solve starts from.
    /// @return The count of extra derivative evaluations spent (0 or 1), for the
    ///         caller to charge to its own counters.
    Index install_solve_scaling(AssemblyEvalSeam &seam, const Vec &x0) const;

    /// @brief THE COLUMN LAYER'S ONE ENTRY: solve_impl, in the column-
    ///        scaled variables when SqpOptions::column_scaling fires, in the caller's
    ///        otherwise. Every public route calls this where it called solve_impl.
    ///
    /// Under kOff it IS solve_impl. A warm start that passes the ingest gate and
    /// carries a usable decision (SqpWarmState::column_factors) is solved under that
    /// decision with no probe. Otherwise it evaluates the caller's Jacobians once
    /// (counted in `evals_values`) at the point the solve's ingest gate admits --
    /// warm.x when the warm start passes that gate, else x0, projected iff
    /// SqpOptions::project_start_point -- computes the factors
    /// (compute_column_scaling, in sqp/problem_scaling.cpp) and, when installed, solves a fresh
    /// assembly and seam over a ColumnScaledModel of `nlp_assembly.model()` from x0 / d with
    /// the warm start mapped in. The answer is mapped out by map_column_scaled_answer,
    /// inside solve_impl and before its `sqp.solve.end` emission; the decision rides
    /// the exported warm start (d, or all ones when unscaled).
    /// The rule point is decided before the ingest's later checks: a kSeeded ingest
    /// that the seeded dual clamp degrades to kCold stands on x0, but the COLUMN factors
    /// were read at warm.x and stay installed for that solve (the row and objective
    /// factors are read again at x0).
    /// Argument refusals are solve_impl's: a mis-sized or non-finite x0, or a seam
    /// and assembly over different providers, is handed to it unscaled to throw.
    SqpResult solve_column_scaled(AssemblyEvalSeam &seam, NlpModelAssembly &nlp_assembly,
                                  const Vec &x0, const detail::SqpWarmState &warm,
                                  SolveBudget budget);

    /// The clamp on the column factors: `column_scaling_factor_max` under kAlways, the shared
    /// `scaling_factor_max` under kAuto (a badly scaled problem's amplification is what kAuto is
    /// for).
    double column_factor_limit() const noexcept {
        return opts_.column_scaling == SqpColumnScaling::kAlways ? opts_.column_scaling_factor_max
                                                                 : opts_.scaling_factor_max;
    }

    /// @brief The column-scaled solve's answer in the CALLER's units,
    ///        called by solve_impl before the `sqp.solve.end` emission whenever
    ///        `column_caller_seam_` is set, so the trace, the result and the ledger
    ///        read one set of counters.
    ///
    /// x = d x~; the multipliers unchanged by the column layer (the row layer's own
    /// map ran in the inner finish); z, the four sqp_* residuals and the shared
    /// diagnostics re-measured on the caller's model at the returned point and
    /// prices (+1 evals_full) -- except a bound price the inner finish exported FROM
    /// THE FEASIBILITY PROBLEM (`finish_record_.exported_feasibility_price`), which is
    /// mapped, z = z~ / d; the exported warm start mapped and stripped of
    /// scaled-space state.
    void map_column_scaled_answer(SqpResult &out);
    /// The same where a column was scaled and it was not done yet, and what the solve had reached
    /// is kept if the model throws there.
    void finish_columns(SqpResult &out);
    /// On a scaled solve, takes back `optimal` or `acceptable` where the measures returned in the
    /// caller's units are outside that word's tolerances. Called by finish_columns, on every solve.
    void confirm_status_in_caller_units(SqpResult &out);
    /// @brief Sets SolveResult::infeasibility_certified, the only place that does: true iff the
    ///        constraints linearized at the returned point are proved to have no solution within
    ///        the variable bounds (detail/sqp/globalization/linearized_infeasibility.h), with the
    ///        returned multipliers as weights. Called by solve_impl on the finished result in the
    ///        caller's units, before the `sqp.solve.end` emission; not for a restoration sub-solve.
    ///
    /// Tried only on a kInfeasible result with stop reason kNone whose multipliers are the
    /// feasibility problem's (`finish_record_.exported_feasibility_price`, false when the exit put
    /// the restoration-entry point back) and whose rows (`finish_record_.returned_rows`) were taken
    /// at exactly the returned x. Otherwise the flag stays false. Without a proof it keeps the
    /// proved distance, if there is one, for the message (last_proved_distance()). No evaluation,
    /// no change of any other field.
    ///
    /// @param caller_seam The seam of the caller's variables: its bounds are read.
    void prove_returned_infeasibility(const AssemblyEvalSeam &caller_seam, SqpResult &out);
    /// The acceptable label's caller-unit half: true on an unscaled solve; on a scaled one
    /// (row/objective or column layer), the point @p x at the engine prices @p lambda_e,
    /// @p lambda_i re-measured (one evaluation, counted in `evals_full`) must pass the caller-unit
    /// stationarity guard at the effective `acceptable_stationarity_tol` and the caller-unit
    /// complementarity at the effective `acceptable_complementarity_tol`
    /// (effective_acceptable_tolerances). The prices are the engine's: finish passes them with the
    /// negative inequality prices set to 0, so the point is judged at the multipliers the result
    /// returns. False
    /// (fails closed) when the prices are caller-scale prices of the restoration problem, on a
    /// non-finite or mis-sized point, and when the evaluation fails (an EvaluationError or a
    /// non-finite value, counted in `evaluation_errors` as at a failed trial evaluation).
    bool acceptable_in_caller_units(AssemblyEvalSeam &seam, SqpResult &out, const Vec &x,
                                    const Vec &lambda_e, const Vec &lambda_i,
                                    bool multipliers_are_caller_scale);

    SqpOptions opts_;
    // The resolved experimental configuration (resolved at construction and set_options(),
    // right after validate(); declared after opts_ and before engine_, which reads it).
    SqpExperimental experimental_;
    bool kernel_selected_ = false;
    // THE COLUMN LAYER'S HAND-OFF TO THE INNER solve_impl, set by
    // solve_column_scaled for exactly the length of that call (a throw included) and
    // null/false/0 otherwise. `column_units_` is d: the convergence test's
    // caller-unit feasibility multiplies each box violation by it, and the iteration
    // events (depth 0, and the first n entries at depth 1) map x and z through it.
    // `column_caller_seam_` is the caller's seam, which map_column_scaled_answer
    // re-measures on. `force_row_scaling_` is kAuto's engagement of the row/objective
    // layer (install_solve_scaling reads it beside row_scaling).
    // `column_probe_evals_` is the rule's Jacobian probe, charged to `evals_values`
    // by solve_impl before its emission (also when the gate did not fire). The
    // restoration sub-solve is a different SqpSolver object and sees none of them.
    const Vec *column_units_ = nullptr;
    AssemblyEvalSeam *column_caller_seam_ = nullptr;
    // The solve's seam and its current engine evaluation (the
    // SolveState's `ev`), the sources of dual_sign_units(); set for the length of solve_impl_body.
    const AssemblyEvalSeam *dual_sign_seam_ = nullptr;
    const NlpEval *dual_sign_ev_ = nullptr;
    mutable detail::DualSignUnits dual_sign_units_;
    bool force_row_scaling_ = false;
    Index column_probe_evals_ = 0;
    // The column report: the rule's -- or the carried decision's --
    // spread and extremes, written onto the result by solve_impl before its
    // `sqp.solve.end` emission so the trace carries them; `column_report_set_` false
    // means the layer did not run (kOff, or a refused call).
    bool column_report_set_ = false;
    double column_report_spread_ = 1.0;
    double column_report_min_ = 1.0;
    double column_report_max_ = 1.0;
    // NO "INFEASIBLE" ONCE A FEASIBLE POINT WAS EVALUATED. The judge of the public solve in
    // flight (set_feasible_point_judge), read where the phase's infeasibility verdict is given,
    // the one place: the verdict is then kStalled. Null on a restoration sub-driver, whose verdict
    // is its parent's to give, and on a solve that did not come in through the public handle.
    const FeasiblePointJudge *judge_ = nullptr;
    bool feasible_point_held() const noexcept;
    // The trust radius of the warm state finish() last exported; 0 before any. A solve on the
    // kernel reads it off its restoration phase.
    double finished_radius_ = 0.0;
    // The answer of this solve is in the caller's columns (finish_columns). Reset at solve_impl's
    // entry.
    bool columns_finished_ = false;
    // WHAT THE MODEL COULD NOT GIVE AT THE RETURNED POINT, which a scaled solve does not ask for
    // (again): set where the solve hands back the iterate that failed, at a restored point without
    // an objective, and where the final measurement or the acceptable label's read failed. Reset
    // at solve_impl's entry.
    struct MissingValues {
        // The constraint values, their Jacobians, or the Lagrangian gradient's sum: nothing is
        // asked for at such a point.
        bool constraints = false;
        bool f = false;
        bool gradient = false;
        bool any() const { return constraints || f || gradient; }
        // Whether a final measurement still has something to read. A verdict that rests on the
        // constraints alone still has them without the objective.
        bool measurable(bool rests_on_rows) const {
            return !any() || (rests_on_rows && !constraints);
        }
    };
    MissingValues missing_at_return_;
    // THE EXIT BEFORE THE ACCEPTABLE LABEL, put back when the measurement after the label fails or
    // the returned measures do not bear the label. Kept on a scaled solve only.
    struct ExitBeforeLabel {
        SolveStatus status = SolveStatus::kNumericalError;
        StopReason reason = StopReason::kNone;
        std::string detail;
        std::optional<IterationSnapshot> best_iterate;
    };
    // See last_proved_distance().
    std::string proved_distance_;
    // What finish() keeps of this solve for the steps that come after it; emptied for each solve.
    struct FinishRecord {
        // WHAT THIS SOLVE'S finish EXPORTED AS z: true when it was the
        // restoration feasibility problem's own bound price (finish's
        // `multipliers_are_caller_scale`), false when it was grad L's. Reset at
        // solve_impl's entry; the non-finite-iterate exit, which bypasses finish,
        // leaves it false.
        bool exported_feasibility_price = false;
        // An exit that cleared the row multipliers cleared z too, which the column layer then does
        // not measure again. Reset at solve_impl's entry.
        bool cleared_prices = false;
        // Whether the absolute limits also held at the returned prices where finish judged an
        // optimal end after the sign sweep; false where the point passed only by the relative test.
        // True when no such cut was judged. Reset at solve_impl's entry.
        bool absolute_at_cut = true;
        std::optional<ExitBeforeLabel> before_label;
        // The best iterate a success status does not report, kept until the final measurement of a
        // scaled solve has succeeded.
        std::optional<IterationSnapshot> withheld_best;
        // THE CALLER'S CONSTRAINTS AT THE RETURNED POINT, unscaled, for
        // prove_returned_infeasibility: kept where a kInfeasible exit has them anyway (the restored
        // point's evaluation; on a scaled solve the caller-unit re-measurement). Reset at
        // solve_impl's entry and consumed at its end.
        std::optional<detail::LinearizedRows> returned_rows;
    };
    FinishRecord finish_record_;
    // ONE engine for the whole driver, deliberately: it is what makes warm seeding
    // possible across majors, and it makes SqpSolver exactly as thread-unsafe as
    // QpEngine -- use one driver per thread.
    //
    // HELD BY unique_ptr, and only because set_options() has to
    // REPLACE it: QpEngine owns a live backend session and declares no
    // assignment, so the transactional swap needs a pointer. Never null between
    // constructor and destructor; every use dereferences without a check.
    std::unique_ptr<QpEngine> engine_;
    // The semismooth-Newton tier's engine, LAZILY CONSTRUCTED and never touched
    // at the shipped default: an SsnEngine owns a live KktFactor, so a plain
    // member would allocate a backend session on every driver. One engine per
    // driver is what keeps its symbolic analysis reusable across majors.
    std::unique_ptr<SsnEngine> ssn_engine_;
    // The interior-point tier's engine, on `ssn_engine_`'s discipline and for the
    // same two reasons: a live backend session per driver, and one symbolic
    // analysis per solve.
    std::unique_ptr<IpqpEngine> ipqp_engine_;
    // The elastic ladder's own tier engine; see
    // `elastic_ipqp_engine()` for why it is a second instance and why its
    // QpOptions carry an infinite trust-region radius. Null unless a rung has
    // actually been solved by the tier.
    std::unique_ptr<IpqpEngine> elastic_ipqp_engine_;
    // The cap-retry's own walk engine; see `cap_retry_engine()` for
    // why it is a second instance and why its QpOptions carry an explicit
    // `max_iter`. Null unless a capped subproblem has actually been retried.
    std::unique_ptr<QpEngine> cap_retry_engine_;
    // The active-set kernel, built at its first use with the options in `opts_.qp`, and dropped by
    // set_options for the same reason as the engines above. Shared only in name: a unique_ptr would
    // need the destructor, which a build without the kernel does not contain.
    std::shared_ptr<detail::KernelQpAdapter> kernel_engine_;
    MainKernelCounts kernel_counts_; // of the last solve, zeroed at the entry of the next
    // The kernel of the elastic rungs, on the terms of kernel_engine_. A second one: each keeps
    // what it knows of its own shape of problem.
    std::shared_ptr<detail::KernelQpAdapter> kernel_rung_engine_;
    ElasticKernelCounts elastic_kernel_counts_;                         // as kernel_counts_
    SideKernelCounts correction_kernel_counts_;                         // the same
    std::vector<RestorationRunKernelCounts> restoration_kernel_counts_; // the same
    /// Keeps what the kernel did in a sub-solve of a phase.
    void keep_kernel_counts(const SqpSolverImpl &phase) {
        restoration_kernel_counts_.push_back({phase.kernel_counts_, phase.elastic_kernel_counts_,
                                              phase.correction_kernel_counts_,
                                              phase.phase_.stop_on_qp_failure});
    }
    /// The kernel of the main subproblem and of its corrections, built if it is not there yet.
    KernelQpAdapter &main_kernel();
    /// Solves the second-order correction `soc_qp` into `mj.qs_soc`, from `seed_soc`, and checks
    /// the answer; whether the kernel solved it. `soc_overrides` are the settings for the
    /// active-set engine.
    bool solve_correction(SolveState &st, MajorState &mj, const QpProblem &soc_qp,
                          const QpSolution &seed_soc, const QpSolveOverrides &soc_overrides,
                          Index iter);
    /// The second-order correction on the kernel of the main subproblem, whose shape it has.
    /// `qs_soc` as a correction of the walk leaves it, but not yet judged as an inexact one.
    QpSolution solve_correction_on_kernel(SolveState &st, const QpProblem &qp,
                                          const QpSolution &seed, const Vec &start_x);
    /// Whether the subproblems, rungs, corrections and phases of a solve are the kernel's.
    bool kernel_alone() const noexcept { return kernel_selected_; }
    /// What a ladder of this solve is given for its rungs: nothing where they are not the kernel's.
    std::optional<ElasticRungKernel> elastic_rung_kernel(const LimitState &limits);
    // What a ladder of this solve is given for its multiplier stop: null is off.
    ElasticStopCounts *elastic_stop() noexcept {
        return kernel_alone() ? &elastic_stop_counts_ : nullptr;
    }
    ElasticStopCounts elastic_stop_counts_; // as kernel_counts_
    void fold_elastic_stop_counts(const SqpSolverImpl &phase) noexcept {
        elastic_stop_counts_.asked += phase.elastic_stop_counts_.asked;
        elastic_stop_counts_.exact += phase.elastic_stop_counts_.exact;
        elastic_stop_counts_.stops += phase.elastic_stop_counts_.stops;
    }
    // The absolute cap `cap_retry_engine_` was built with, so a request for a
    // different one rebuilds rather than silently running at the old cap.
    // Meaningless while the pointer is null.
    Index cap_retry_engine_cap_ = 0;
    // The retry ladder's R3 walk engine: `opts_.qp` with the OTHER working-set
    // algebra. Null unless a routed failure has taken that rung.
    std::unique_ptr<QpEngine> algebra_retry_engine_;

    // --- The console composition ---
    //
    // ON THE DRIVER, NOT ON AN ENGINE, and that matters: `set_options` drops
    // every lazy engine -- all THREE of them, the elastic
    // ladder's own tier instance included (`ssn_engine_`, `ipqp_engine_`,
    // `elastic_ipqp_engine_`) -- so anything held there would be rebuilt behind
    // the caller's back. Neither sink type is copyable or movable and neither is
    // `SqpSolver`, so the pointers `fanout_` holds into this object are stable.
    //
    // Both are REBUILT at every solve entry from `opts_.common.print_level`,
    // `user_trace_` and `is_restoration_sub_driver_`, and both stay null on a
    // driver that never prints -- every driver at the SQP's default
    // `print_level` of 3, and the restoration sub-driver at any level.
    std::unique_ptr<ConsoleTraceSink> console_;
    std::unique_ptr<FanOutTraceSink> fanout_;
    // The trace sink, held here because `ipqp_engine_` is lazy; `ipqp_engine()`
    // applies it at first-use construction.
    // THE SINK THE CALLER ATTACHED. `attach_trace` writes THIS
    // one; `ipqp_trace_` below is what a solve actually writes to.
    TraceSink *user_trace_ = nullptr;
    // THE EFFECTIVE SINK: `user_trace_` alone, this driver's console alone, or
    // a fan-out over both. Composed at solve entry and read by every emit site,
    // by the lazily-created IPQP engine and by the restoration sub-driver -- so
    // a nested solve's depth-1 lines reach the caller's sink exactly as they do
    // with no console attached. The name predates the composition and is kept
    // so the fifteen read sites did not have to move for a rename.
    //
    // WHAT IT HOLDS WHEN: BETWEEN solves it
    // holds the USER's pointer, which `attach_trace` writes here as well so a
    // caller reading the effect of its own call sees what it attached; only
    // DURING a solve does it hold the effective sink. Read it as "the sink the
    // current solve writes to", never as "the composition".
    TraceSink *ipqp_trace_ = nullptr;
    /// A top-level `solve.begin` was delivered and its `solve.end` has not completed.
    bool trace_solve_open_ = false;

    // The driver-owned emit site of `ipqp.route`, the kIpqp dispatch arm's own facts.
    void emit_trace_route(const IpqpRouteTraceEvent &event) const;
    void emit_trace_fallback_verdict(const SqpFallbackVerdictTraceEvent &event) const;
    /// Emits the `iter` record of one history row (the record `history` keeps).
    void emit_trace_iter(const IterationRecord &record) const;
    /// Writes a `message` record; `build` returns the event and runs only when a sink is attached.
    template <class Build> void emit_message(Build &&build) const;
    /// A message that carries only its kind and `iter`.
    void emit_note(MessageKind kind, Index iter) const;
    /// `publish_stop`, plus the `stop_at_iteration` message for a callback or token stop (depth 0).
    void publish_stop_at(Index iter, StopReason reason, std::string detail);
    /// The census `solve.begin` carries: the problem's, or (a sub-solve) the parent's.
    ProblemStatistics trace_statistics_;
    // The NEXT kIpqp subproblem's seed, and the tier's one staging slot. Two
    // writers: the staged currency's unflattened zL/zU/mu at solve entry (the
    // FIRST subproblem's seed), and, under `ipqp_reseed_after_disproval`, rung
    // A's certified solution on a disproval. Empty when nothing is
    // staged, the mode is not kIpqp, or the grade came out cold. Spent at the
    // next tier entry, whenever that is.
    std::optional<IpqpSeed> ipqp_staged_seed_;
    // The proximal level to EXPORT on this solve's SqpWarmState, and the point it was
    // reached at (sqp_warm_state.h's `prox_sigma`/`prox_center_*` block). A member
    // rather than a local because solve_impl has a dozen exits and
    // make_warm_start is static; reset at the top of every solve_impl call.
    double ssn_prox_sigma_out_ = 0.0;
    // The CENTRE's own high-water mark, which is NOT ssn_prox_sigma_out_: the
    // level is taken over every SSN subproblem, the centre only over CERTIFYING
    // ones.
    double ssn_prox_center_sigma_out_ = 0.0;
    Vec ssn_prox_center_x_out_, ssn_prox_center_lambda_out_;
    // Writes `out.best_iterate` from `record.best` when the tracker
    // ran and `status` is not kOptimal or kAcceptable.
    void attach_best_iterate(const RecordState &record, SolveStatus status, SqpResult &out) const;
    // Prox-centre lifts through the solve's equality basis whose inflated a-posteriori estimate
    // failed its check since the driver last folded them into
    // SqpEqualityBasisReport::lift_refusals.
    Index eq_prox_lift_failures_ = 0;
    // False on the driver the RESTORATION PHASE constructs for itself, which
    // bounds the recursion at one level. See the private constructor.
    bool allow_restoration_ = true;

    // True on that same driver and on NO other: the ONE
    // driver in this library that never prints, whatever `common.print_level`
    // says. Read only where the effective sink is composed, at solve entry.
    // Every other driver -- restoration allowed or not -- builds its console at
    // the tiers the print level names.
    bool is_restoration_sub_driver_ = false;
    // Declared bound values read as absent this solve (adopt_assembly_threshold).
    Index solve_absent_bounds_ = 0;

    // THE STOP REASON AND THE INTERRUPTED SOLVE: see last_stop_reason(),
    // last_stop_detail(), last_unmeasured_reason(), inner_failures(), take_interrupted_result() and
    // last_result(). All but the last are reset at every solve_impl entry.
    StopReason last_stop_reason_ = StopReason::kNone;
    /// Whether the ending rests on the constraints alone, so that its final measurement needs no
    /// objective: an infeasible verdict, and the end where the second-order check refuted one.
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
    // Publishes an exit's reason and detail.
    void publish_stop(StopReason reason, std::string detail) {
        last_stop_reason_ = reason;
        stop_detail_ = std::move(detail);
    }
    // True while the iterate is still the point the solve started from.
    bool at_start_point(const SolveState &st) const;
    // The non-finite quantity at the iterate (its evaluation, else its
    // subproblem), or the model's own words when it threw, and where.
    std::string describe_nonfinite_point(const SolveState &st, Index iter) const;
    /// @brief The first-order test at an iterate whose only non-finite subproblem block is the
    ///        Lagrangian Hessian (qp-degen D2): least-squares prices without second derivatives
    ///        (detail::hessian_free_multipliers), measured by the convergence test. True, with the
    ///        prices and their measurement written, when they pass it.
    bool hessian_free_certificate(SolveState &st, const MajorState &mj, AssemblyEvalSeam &seam,
                                  Vec &lambda_e, Vec &lambda_i, SqpKkt &kkt);
    /// @brief The convergence test's four conjuncts on measurement @p k: stationarity, the
    ///        engine-unit feasibility gate of @p gates, NLP complementarity and the dual sign.
    bool convergence_conjuncts(const SqpKkt &k, const detail::FeasibilityGates &gates) const;
    /// @brief May a restoration phase, converged at its iterate, end there (sub-driver only)? Yes
    ///        where the original rows are met, where the relative end test holds
    ///        (relative_end_test.h), and after kRelativeEndTestRefusals refusals in a row without a
    ///        fall of the violation. Not asked after a step that kept the point and
    ///        the multipliers: the phase can get no further. The parent asks the test again.
    ///        Counts its refusals in @p st.
    bool phase_may_end_here(SolveState &st, const AssemblyEvalSeam &seam) const;
    /// @brief The original rows' values at a restoration sub-driver's iterate.
    void restoration_wrapper_original_rows(const IterateState &iterate, Vec &ce, Vec &ci) const;
    /// @brief The convergence test's reading of the point @p x with evaluation @p ev,
    ///        measurement @p k and these prices: the conjuncts and, on a scaled solve, the
    ///        caller-unit feasibility guard and caller_optimal_verdict. No model call, no
    ///        factorization, nothing written: the multiplier polish, which factorizes, is not
    ///        tried.
    detail::TestReading read_test(const SolveState &st, const AssemblyEvalSeam &seam,
                                  const NlpEval &ev, const Vec &x, const SqpKkt &k,
                                  const Vec &lambda_e, const Vec &lambda_i) const;
    /// @brief THE PROJECTED ZERO STEP'S TEST (v0.2.2): read_test at the major's x with the
    ///        multipliers of the subproblem answer @p qs, as a committed zero step would present
    ///        them at the next major.
    detail::TestReading test_answer(const SolveState &st, const AssemblyEvalSeam &seam,
                                    const QpSolution &qs) const;
    /// @brief Does the point x + p pass the test with @p qs's multipliers, p being the step of
    ///        @p qs projected onto the box around x? One full evaluation, counted in
    ///        `evals_full`; false without one where p is zero. Asked where only the bounds'
    ///        products keep x from passing: such a step is then committed, not replaced by zero.
    bool projected_step_passes(SolveState &st, AssemblyEvalSeam &seam, const QpSolution &qs);
    /// @brief THE MOVE ONTO THE BOUNDS: where only the bounds' price times distance keeps the
    ///        major's x from passing (read_test), moves every variable whose own product exceeds
    ///        optimality_tol onto the side its price pays for and evaluates there once. Adopts the
    ///        point (x, its evaluation and `mj.kkt`; the multipliers stay) when the whole test
    ///        passes at it and it is not worse than x in both f and feasibility. At most one
    ///        attempt per point and multipliers.
    /// @return True when the point was adopted; it then passes the convergence test.
    bool try_move_onto_bounds(SolveState &st, MajorState &mj, AssemblyEvalSeam &seam);
    /// @brief Is this solve scaled (the row/objective layer installed, or column factors)? The
    ///        optimal tier's caller-unit half applies exactly then; an unscaled solve's engine
    ///        units are the caller's.
    bool caller_units_differ(const SolveState &st) const;
    /// @brief THE CALLER-UNIT HALF OF THE OPTIMAL TIER (v0.2.2) on a scaled solve, at the point
    ///        @p x with evaluation @p ev and the prices of @p k: the stationarity guard
    ///        (detail::caller_stationarity_guard) with the column factors, unit ones when no
    ///        column is scaled, and the complementarity over the objective factor, both against
    ///        @p tol. No model call, no factorization.
    detail::CallerOptimalVerdict
    caller_optimal_verdict(const SolveState &st, const AssemblyEvalSeam &seam, const NlpEval &ev,
                           const Vec &x, const SqpKkt &k, const Vec &lambda_e, const Vec &lambda_i,
                           const detail::OptimalityLimits &tol) const;
    // The exact-Hessian subproblem at the iterate. An EvaluationError from the
    // Hessian propagates at the start point of a top-level solve and otherwise
    // hands back a subproblem with a NaN Hessian, which the subproblem guard
    // rejects (rollback, or the exit). `at_an_end`: x has passed the test (ask_at_end,
    // MajorState::passed_before_asking), and the error never propagates.
    QpProblem build_exact_subproblem(SolveState &st, AssemblyEvalSeam &seam, bool at_an_end);
    // Folds SqpOptions::caller_step_limit into `st.subproblem.qp`'s box and records its sides.
    void limit_subproblem_step(SolveState &st) const;
    // Runs while an exception unwinds solve_impl_body; see the recorder there.
    void record_interrupted_solve(SolveState &st, const AssemblyEvalSeam &seam) noexcept;
    // The same record for an exception that arrives after solve_impl_body returned, from the
    // caller-unit measurement of a column-scaled answer. `out` has its x, multipliers and z in
    // the caller's units and variables already.
    void keep_interrupted_answer(SqpResult out) noexcept;
    // THE STATUS AFTER A FINAL MEASUREMENT IN WHICH SOMETHING FAILED (a scaled solve measures the
    // point it returns once more in the caller's units). It changes only if the verdict rests on
    // what failed: kOptimal then becomes kNumericalError, kNonFiniteIterate, and so does
    // kInfeasible where the constraints were not measured; an acceptable label is taken back. A
    // limit, a stop and a failure exit stay, and so does an infeasible verdict that misses only
    // the objective. The point and its multipliers stay; return-best never replaces them.
    void settle_verdict(SqpResult &out, bool verdict_measured, const std::string &why);

    // The QP dump file names' solver token: unique per driver in the process.
    std::uint64_t dump_solver_id_ = detail::next_qp_dump_solver_id();
    // A per-solver-lifetime count of restoration phase runs: the sub-driver ledger prefix.
    Index restoration_phase_runs_ = 0;
    // The strategy's judgement of the trial @p x with its values @p ev. In a phase judged by the
    // violation the trial is first given its closed-form slacks and measured again, and
    // @p ctx.f_new is read there; where it is accepted @p x and @p ev are replaced by that point.
    StepVerdict judge_trial(SolveState &st, AssemblyEvalSeam &seam, StepContext &ctx, Vec &x,
                            NlpEval &ev);
    // THE LEAST POINT of a restoration entry: of the iterates of all its runs, whatever their
    // slacks carried, the one with the smallest largest miss of a row, over EVERY row, also those a
    // run did not carry. Its x-block, the miss, and the phase's multipliers there (0 on a row that
    // was not carried). Only this one is kept: another feasible iterate, where the objective is
    // finite, can be lost beside it. The entry holds it (RestorationState::least_point);
    // the sub-driver writes to it at every measured pass.
    struct LeastPoint {
        double miss = std::numeric_limits<double>::infinity();
        Vec x, lambda_e, lambda_i, z;
    };
    // What the restoration phase sets on its sub-driver for one sub-solve; on every other driver
    // it is as declared here. `stall_fired` is the one answer.
    struct PhaseInputs {
        // THE PER-VARIABLE BOUND-ACTIVITY TOLERANCE OF THE CONVERGENCE MEASUREMENT, or
        // empty for the scalar `feas_tol` every other driver uses. Set only by the restoration
        // phase on its sub-driver: RestorationModel::bound_activity_tolerance, so a slack is
        // bound-active only while the violation it carries is inside feas_tol. See
        // `measure_kkt`.
        Vec bound_tol;
        // THE QUASI-NEWTON STRUCTURAL BLOCK: the leading variables B acts on
        // under SqpHessianMode::kLbfgsDamped, or -1 for all of them. Set only by the restoration
        // phase on its sub-driver -- the wrapper's x-block, its slack columns carrying no
        // curvature.
        Index qn_vars = -1;
        // THE CALLER STEP LIMIT'S BLOCK ON A RESTORATION SUB-DRIVER: the wrapper's x-block width
        // and the parent's column factors (null: none). Set only by the restoration phase; the
        // slack columns are not limited.
        Index step_limit_block = -1;
        const Vec *step_limit_factors = nullptr;
        // The parent's column factors on a restoration sub-driver (null: none), for the lengths of
        // the relative end test.
        const Vec *column_units = nullptr;
        // THE PHASE'S CURVATURE SWITCH: set only by the restoration phase on its
        // sub-driver under SqpOptions::restoration_curvature == kModelThenRegularized. The
        // first failed subproblem then ends this sub-solve at its iterate, and an exhausted
        // elastic tier's refused nested request is counted the same way
        // (`restoration_curvature_switches`), for the parent to restart on the regularized model.
        bool stop_on_qp_failure = false;
        // THE PHASE'S WRAPPER, set by the restoration phase on its sub-driver
        // for the length of one sub-solve: the best tracker reads the parent's violation off it
        // (`restoration_best_improves`). Null on every other driver, which keeps the shared order.
        const RestorationModel *wrapper = nullptr;
        LeastPoint *least_point = nullptr;
        // The rows a phase carries where it does not carry them all; null: all.
        const detail::EqualityRowSubsetModel *rows = nullptr;
        // WHETHER THIS DRIVER IS A PHASE JUDGED BY THE VIOLATION (restoration.h, WHICH JUDGE A
        // RESTORATION PHASE HAS): set by the phase with the strategy it gives the sub-driver.
        bool by_violation = false;
        // THE PHASE'S STALL WINDOW, owned by the parent's phase and shared by
        // its runs; null on every other driver. `stall_offset` is the phase's
        // factorizations spent before this run, so the window reads the phase's cumulative count.
        // `stall_fired` tells the parent that this sub-solve's kWorkLimit is the
        // stall's, not the caller's ceiling.
        RestorationStallWindow *stall = nullptr;
        Index stall_offset = 0;
        bool stall_fired = false;
    };
    PhaseInputs phase_;

    // Is a public solve on THIS driver currently running? Set by an RAII guard
    // at solve_impl()'s entry -- the ONE place all four public solve() overloads
    // funnel through exactly once, since they NEST -- and cleared on every exit,
    // a throw included. Read by set_options() and attach_trace(), which refuse
    // to replace the options -- and the sink -- a solve is running under. The
    // restoration phase builds a DISTINCT nested driver of this class, so it
    // never re-enters this object's guard. (The INTERIOR-POINT engine's
    // restoration is not like this: it runs in place on the one solver. Its own
    // guard comment says so.)
    bool solve_in_flight_ = false;

    // Has a public solve() of this driver not returned yet? Wider than the flag
    // above (see detail/solver/solve_in_flight.h); read by enter_public_solve().
    bool public_solve_in_flight_ = false;

    // See attach_ledger's doc comment above for the whole contract;
    // nullptr (ledger_) is "off", exactly like QpEngine's own ledger_.
    Ledger *ledger_ = nullptr;
    std::string label_prefix_;
    Index solve_counter_ = 0;

    // --- Warm-start currency state ---
    // Both per-instance: the restoration phase's nested driver shares neither.
    //
    // The value captured at the end of the last COMPLETED solve, valid only while
    // solve_completed_ is true.
    WarmStart completed_warm_;
    // True once a public solve() has RETURNED on this instance. A call that
    // threw never reaches the capture and so does not arm this; convergence
    // is NOT required (the caller reads the verdict from SqpResult::status).
    bool solve_completed_ = false;
    // staged_warm_ / warm_staged_ went with stage_warm_start.
    //
    // THE PAYLOAD'S ONE PIECE OF CALL-SCOPE STATE, in their place: how many
    // polish extensions the ingest DROPPED because the payload was the
    // multipliers-only form. It is a member rather than a local because
    // consume_payload runs in the public entry's frame, one call above
    // solve_impl, while the counter it feeds is written by record_solve -- the
    // ONE point every public overload funnels through. Reset at the top of
    // every consume (payload and cold alike), so nothing leaks between solves.
    //
    // READ TWICE, in solve_impl just before the
    // `sqp.solve.end` trace emission and again in record_solve. The event
    // carries the whole counters object, so a single write in record_solve --
    // which runs ABOVE the emission -- traced 0 where the result and the
    // ledger reported 1. Nothing between the two reads can move the member.
    Index payload_polish_ignored_ = 0;

    // --- The shared per-iteration callback ---
    // No arming flag beside it: an installed std::function is armed and an
    // empty one is not, which is the whole of clear_iteration_callback().
    // NOT carried into the restoration sub-driver's `opts_`; the sub-driver is
    // handed a FORWARDER instead (see enter_restoration), which stamps the
    // depth and latches a stop on THIS driver.
    IterationCallback iteration_callback_;

    // WHAT THAT CALLBACK DECLARED IT READS, and the only thing
    // `measure_iterate`'s snapshot prepares beyond the row's own scalars. kVectors | kDiagnostics
    // is what the default-argument set_iteration_callback() installs and what a
    // clear resets to, so a driver with no callback carries no narrowing into
    // the next attach. FORWARDED into the restoration sub-driver beside the
    // forwarder itself (see enter_restoration).
    IterationPayload iteration_payload_ = kDefaultIterationPayload;
    // WHICH ROWS THE CALLBACK IS SHOWN. kTopLevel installs no restoration
    // forwarder (see enter_restoration).
    CallbackScope iteration_scope_ = CallbackScope::kTopLevel;
    // The Problem the public handle is solving, for the row-space `lambda` of an
    // event; null on every internal route (concatenation). Not owned.
    const Problem *callback_rows_ = nullptr;
    // The event's composed `lambda`, `g` and `violation`, reused across events.
    Vec event_lambda_scratch_;
    Vec event_g_scratch_;
    Vec event_violation_scratch_;

    // THE IN-FLIGHT GUARD AND THE DEFERRED CHANGE.
    // `callback_in_flight_` is true for exactly the duration of one
    // invocation of `iteration_callback_`; a set_/clear_iteration_callback()
    // made in that window parks its new value here instead of assigning the
    // std::function that is running, which would destroy the callable's storage
    // -- and its captures -- underneath itself. An ENGAGED optional holding an
    // EMPTY function is a deferred clear; engaged and non-empty is a deferred
    // replacement; disengaged is "nothing pending".
    bool callback_in_flight_ = false;
    std::optional<IterationCallback> pending_callback_;
    // The mask parked beside `pending_callback_`, and engaged exactly when it
    // is: the two are written together at every setter and applied together at
    // every safe point, so a deferred attach cannot land with the previous
    // consumer's mask.
    IterationPayload pending_payload_ = kDefaultIterationPayload;
    // The scope parked beside `pending_callback_`, written and applied with it.
    CallbackScope pending_scope_ = CallbackScope::kTopLevel;
    // THE RESTORATION SUB-DRIVER CURRENTLY SOLVING, or null.
    // NON-OWNING and valid for exactly the duration of that sub-solve: it is
    // set immediately before `sub.solve(...)` in enter_restoration and cleared
    // by a scope guard on every exit, a throw included. It exists for one
    // purpose -- so the apply point can push a mask a depth-1 callback changed
    // down to the driver that will prepare the next depth-1 event.
    SqpSolverImpl *restoration_sub_ = nullptr;
    // Hands `iteration_payload_` to the active restoration sub-driver and to
    // whatever sub-driver IT has active, to any depth. Called from the one
    // apply point; see its definition for why this is an assignment and not a
    // park.
    void push_payload_to_restoration_sub();
    // WHICH SAFE POINT the parked value belongs to. False: the
    // statement after the running callback returns. True: the next solve's
    // entry, which is where a value parked by a SINK method is applied.
    bool pending_callback_at_entry_ = false;

    // When this solve's public entry was taken, for
    // IterationEvent::elapsed_seconds. Written ONCE PER CALL, by the outermost
    // public overload the caller entered: a model-taking
    // entry stamps it before it lays its assembly and carries the stamp down
    // through solve_from_entry, so the assembly lay is INSIDE the boundary, on
    // the same footing as SqpResult::wall_seconds. An assembly-taking entry stamps
    // it after its own refusals, where it always did. INFORMATIONAL, never
    // asserted (CLAUDE.md section 7).
    std::chrono::steady_clock::time_point entry_time_{};

    /// Events delivered so far in this solve, for IterationEvent::event_index:
    /// depth-0 rows and the forwarded depth-1 rows alike. Zeroed with `entry_time_`.
    Index event_count_ = 0;

    // THE INTRA-ITERATION STOP FLAG: `detail::stop_flag(budget.stop)`
    // for the solve in flight, null otherwise. Handed to every QP engine this driver
    // owns but the cap retry's, and withdrawn from the walk around the SOC re-solve,
    // which is not a safe point. Cleared at every solve exit.
    const std::atomic<bool> *qp_stop_ = nullptr;
    void arm_qp_stop(const std::atomic<bool> *flag) noexcept;

    friend struct SqpSolverAccess;
};

/// Reaches the implementation behind a public SqpSolver. For tests that need
/// state no public method exposes; befriended by SqpSolver.
struct SqpSolverAccess {
    static SqpSolverImpl &impl(SqpSolver &solver) { return solver.impl(); }
    static const SqpSolverImpl &impl(const SqpSolver &solver) { return solver.impl(); }
    /// The engine of the elastic ladders' rungs exists and keeps labels of an earlier rung. Only in
    /// a build with the QP kernel.
    static bool rung_kernel_keeps_labels(const SqpSolver &solver);
    /// The engine of the iteration-cap retry, or of the other-algebra retry, exists and keeps state
    /// of an earlier QP.
    static bool cap_retry_keeps_state(const SqpSolver &solver) {
        const auto &e = solver.impl().cap_retry_engine_;
        return e != nullptr && e->hot_state() != nullptr;
    }
    static bool algebra_retry_keeps_state(const SqpSolver &solver) {
        const auto &e = solver.impl().algebra_retry_engine_;
        return e != nullptr && e->hot_state() != nullptr;
    }
    /// True when no stop flag is held by the driver or by any QP engine it owns
    /// (the flag is withdrawn at every solve exit).
    static bool qp_stop_disarmed(const SqpSolver &solver) {
        const SqpSolverImpl &d = solver.impl();
        const auto off = [](const auto &e) { return e == nullptr || e->stop_flag() == nullptr; };
        return d.qp_stop_ == nullptr && off(d.engine_) && off(d.ssn_engine_) &&
               off(d.ipqp_engine_) && off(d.elastic_ipqp_engine_) && off(d.cap_retry_engine_) &&
               off(d.algebra_retry_engine_);
    }
    /// The thread count in force on the walk engine's live K0 factor. The solver builds that
    /// engine with itself, so there is always one to read: a hot handle, which exports the same
    /// factor, exists only when the last subproblem ended at a KKT point.
    static int walk_tier_threads(const SqpSolver &solver) {
        return solver.impl().engine_->num_threads();
    }
    /// The thread count in force on the SSN tier's live factor, or -1 before the
    /// solver has built that tier (the tiers are built lazily at first use).
    static int ssn_tier_threads(const SqpSolver &solver) {
        return solver.impl().ssn_tier_num_threads();
    }
    /// The thread count in force on the IPQP tier's live KKT factorization, or -1
    /// before the solver has built that tier.
    static int ipqp_tier_threads(const SqpSolver &solver) {
        return solver.impl().ipqp_tier_num_threads();
    }
    /// The SsnOptions the driver hands its SSN subproblems (with `prox_sigma_init` as
    /// the starting shift): the forwarding of the SSN levers, read without a solve.
    static SsnOptions ssn_options(const SqpSolver &solver, double prox_sigma_init) {
        return solver.impl().ssn_options(prox_sigma_init);
    }
};

} // namespace hven::detail
