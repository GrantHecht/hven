// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// sqp_evaluation.cpp -- measures a point: the values of the model, the KKT residuals, the bound
// multipliers. Also, for several files: the checks of a subproblem's data, the projection of a step
// onto its bounds, and which bounds of an answer are only the step limit. Several functions here
// catch the model's `EvaluationError`, among them `trial_values` for a trial point.
// Not here: building subproblems (sqp_subproblem.cpp), the end of a solve (sqp_termination.cpp).

#include "sqp_evaluation.h"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <exception>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

#include <Eigen/SparseCore>
#include <fmt/format.h>

#include <hven/core/errors.h>
#include <hven/detail/core/finite_screen.h>
#include <hven/detail/kkt/kkt_factor.h>
#include <hven/detail/model/feasible_point.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/solver/result_message.h>
#include <hven/detail/sqp/inner_boundary.h>
#include <hven/detail/sqp/qp_inexact_acceptance.h>
#include <hven/detail/sqp/sqp_engine_selection.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/detail/warmstart/sqp_warm_state.h>
#include <hven/linear/symmetric_factor.h>

namespace hven::detail {

/// The instant at which a limit of `seconds` from `start` is reached, or none where the clock
/// cannot represent it.
std::optional<std::chrono::steady_clock::time_point>
deadline_from(std::chrono::steady_clock::time_point start, double seconds) {
    using Clock = std::chrono::steady_clock;
    using Seconds = std::chrono::duration<double>;
    const double room = Seconds(Clock::time_point::max() - start).count();
    if (!(seconds < room * (1.0 - 1e-9)))
        return std::nullopt;
    return start + std::chrono::duration_cast<Clock::duration>(Seconds(seconds));
}

bool deadline_passed(const std::optional<std::chrono::steady_clock::time_point> &deadline) {
    return deadline && std::chrono::steady_clock::now() >= *deadline;
}

// Since `start`; the time limit of a solve is read with it.
double seconds_since(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

// The column factors that lead to the caller's units: `installed`, or ones, held in @p storage,
// where the variables are not scaled.
const Vec &column_factors_or_ones(const Vec *installed, Index n, Vec &storage) {
    if (installed != nullptr) {
        return *installed;
    }
    storage = Vec::Ones(n);
    return storage;
}

// A pointer that owns nothing, as an assembly wants a shared_ptr and the model belongs to the
// caller of `solve`, who keeps it alive during the call.
std::shared_ptr<const NlpModel> borrow_model(const NlpModel &model) {
    return std::shared_ptr<const NlpModel>(std::shared_ptr<const void>(), &model);
}

// The pattern of one block of an assembly, over the block's own rows. The values mean nothing.
SpMatRM laid_pattern(const NlpModelAssembly &nlp_assembly, ClaimBlock block, Index row_offset,
                     Index rows) {
    std::vector<Eigen::Triplet<double>> t;
    t.reserve(static_cast<std::size_t>(block.count));
    for (int k = block.start; k < block.start + block.count; ++k) {
        t.emplace_back(nlp_assembly.kkt_claim_rows()(k) - row_offset,
                       nlp_assembly.kkt_claim_cols()(k), 1.0);
    }
    SpMatRM m(rows, nlp_assembly.model().n());
    m.setFromTriplets(t.begin(), t.end());
    m.makeCompressed();
    return m;
}

// The box is read entry by entry for i < n, and a shorter one would be read out of bounds in
// Release, where the assertion of Eigen is off. Checked before the assembly is built, so that the
// message names both blocks and the entry that was called.
void require_declared_box(const NlpModel &model) {
    const Index n = model.n();
    if (model.lower().size() != n || model.upper().size() != n) {
        throw std::invalid_argument(
            fmt::format("SqpSolver::solve: model.lower()/model.upper() are sized ({}, {}), "
                        "expected ({}, {}) (= model.n())",
                        model.lower().size(), model.upper().size(), n, n));
    }
}

// The first variable that is fixed at an infinity (both bounds +inf, or both -inf), or -1. No point
// has such a value, and shifted by the iterate it would be a bound that no QP engine takes. The
// model layer lets the pair pass (AssemblyDeclaration::validate).
Index variable_fixed_at_infinity(const Vec &lower, const Vec &upper) {
    const Index n = std::min(lower.size(), upper.size());
    for (Index i = 0; i < n; ++i) {
        if (lower(i) == upper(i) && !std::isfinite(lower(i))) {
            return i;
        }
    }
    return -1;
}

// Copies the measurement of the point that is returned. Not kkt.z: a restoration replaces it, so
// the caller writes `out.z`.
void record_terminal_kkt(SqpResult &out, const SqpKkt &kkt) {
    out.convergence.stationarity = kkt.stationarity;
    out.convergence.feasibility = kkt.feasibility;
    out.convergence.complementarity = kkt.complementarity;
    // residual() is a std::max, whose answer for a NaN depends on the order of its arguments: so a
    // NaN stationarity is asked for.
    out.convergence.kkt_residual =
        std::isnan(kkt.stationarity) ? std::numeric_limits<double>::quiet_NaN() : kkt.residual();
}

// Sets what only makes sense in the scaled problem to the values that say "not given"
// (sqp_warm_state.h). The funnel width bounds the violation of the scaled rows, from which that of
// the caller's rows does not follow; the regularizations are in scaled units; the factorization is
// of another matrix; the proximal centre belongs to the scaled problem.
//
// `tr_radius` is not touched: scaled rows leave the variables alone. Where the variables are scaled
// the callers reset it.
void drop_scaled_space_state(detail::SqpWarmState &warm) {
    warm.funnel_width = -1.0;
    warm.primal_delta = -1.0;
    warm.dual_mu = -1.0;
    warm.hot = nullptr;
    warm.prox_center_x = Vec();
    warm.prox_center_lambda = Vec();
    warm.prox_sigma = 0.0;
    warm.has_prox_center = false;
}

// In the caller's units. `column_units` is d where the variables are scaled, x = d x~: a miss of a
// bound is then d_j times that of the scaled problem. Null without.
CallerScaleRowMeasures caller_scale_row_measures(const Vec &lo, const Vec &up, const NlpEval &ev,
                                                 const Vec &x, const detail::ProblemScaling &sc,
                                                 const Vec *column_units) {
    CallerScaleRowMeasures m;
    for (Index i = 0; i < ev.ce.size(); ++i) {
        const double r = sc.active ? ev.ce(i) / sc.eq_rows(i) : ev.ce(i);
        m.feasibility = std::max(m.feasibility, std::abs(r));
        m.violation_l1 += std::abs(r);
    }
    for (Index j = 0; j < ev.ci.size(); ++j) {
        const double r = sc.active ? ev.ci(j) / sc.ineq_rows(j) : ev.ci(j);
        m.feasibility = std::max(m.feasibility, std::max(0.0, r));
        // Not std::max(0.0, r), which would drop a NaN (constraint_violation_l1).
        m.violation_l1 += (r > 0.0 || std::isnan(r)) ? r : 0.0;
    }
    // Scaled rows leave the box alone; only scaled variables change these two.
    for (Index i = 0; i < x.size(); ++i) {
        const double unit = column_units != nullptr ? (*column_units)(i) : 1.0;
        m.feasibility = std::max(m.feasibility, unit * std::max(0.0, lo(i) - x(i)));
        m.feasibility = std::max(m.feasibility, unit * std::max(0.0, x(i) - up(i)));
    }
    return m;
}

// The l1 violation in the caller's row units, summed as constraint_violation_l1 does, so that
// without scaling the two are equal to the last bit.
double violation_l1_caller_units(const Vec &ce, const Vec &ci, const detail::ProblemScaling &sc) {
    double h = 0.0;
    for (Index i = 0; i < ce.size(); ++i) {
        h += std::abs(sc.active ? ce(i) / sc.eq_rows(i) : ce(i));
    }
    for (Index j = 0; j < ci.size(); ++j) {
        const double v = sc.active ? ci(j) / sc.ineq_rows(j) : ci(j);
        h += (v > 0.0 || std::isnan(v)) ? v : 0.0;
    }
    return h;
}

// The same sum for the rows of the QP at the step p. Null for a step that is not finite, and where
// the QP has not the rows of the model (an equality basis leaves some out): it would be the number
// of another problem.
std::optional<double> linearized_violation_l1(const QpProblem &qp, const Vec &p, Index model_me,
                                              Index model_mi, const detail::ProblemScaling &sc) {
    if (p.size() != qp.n() || !p.allFinite() || qp.me() != model_me || qp.mi() != model_mi ||
        (sc.active && (sc.eq_rows.size() != model_me || sc.ineq_rows.size() != model_mi))) {
        return std::nullopt;
    }
    Vec ce = Vec::Zero(model_me);
    Vec ci = Vec::Zero(model_mi);
    if (model_me > 0) {
        ce = qp.Ae * p - qp.be;
    }
    if (model_mi > 0) {
        ci = qp.Ai * p - qp.bi;
    }
    return violation_l1_caller_units(ce, ci, sc);
}

// The bound multipliers after the row multipliers were changed: the entry of grad L, at each
// variable that had one or is within `activity_tol` of a bound (as in evaluate_kkt).
Vec reform_bound_prices(const Vec &z, const Vec &grad_lag, const Vec &x, const Vec &lo,
                        const Vec &up, std::optional<double> activity_tol) {
    Vec out = z;
    for (Index i = 0; i < out.size(); ++i) {
        if (z(i) != 0.0 ||
            (activity_tol && (x(i) - lo(i) <= *activity_tol || up(i) - x(i) <= *activity_tol))) {
            out(i) = grad_lag(i);
        }
    }
    return out;
}

std::optional<double> linearized_violation_all_rows(const NlpEval &ev, const Vec &p,
                                                    const detail::ProblemScaling &sc) {
    if (p.size() != ev.grad.size() || !p.allFinite()) {
        return std::nullopt;
    }
    Vec ce = ev.ce;
    Vec ci = ev.ci;
    if (ce.size() > 0) {
        ce += ev.Je * p;
    }
    if (ci.size() > 0) {
        ci += ev.Ji * p;
    }
    return violation_l1_caller_units(ce, ci, sc);
}

Vec warm_start_prices(const Vec &z) {
    return z.unaryExpr([](double v) { return detail::is_finite(v) ? v : 0.0; });
}

DeclaredDiagnosticsStash stash_declared_diagnostics(const NlpEval &ev, const SqpKkt &kkt,
                                                    const Vec &x, const Vec &lambda_i,
                                                    const Vec &lo, const Vec &up,
                                                    bool duals_describe_the_measurement,
                                                    std::optional<double> bound_activity_tol) {
    DeclaredDiagnosticsStash out;
    if (!kkt.finite) {
        // Not measured: a 0 would read as converged.
        return out;
    }
    // From grad_lag and not from the gradient and the Jacobians: summed a second time it could
    // differ. Nothing is left out, as this engine eliminates no variable.
    out.d = detail::compute_declared_diagnostics_from_grad_lag(
        x, lambda_i, kkt.z, kkt.grad_lag, ev.ce, ev.ci, lo, up, {}, bound_activity_tol);
    out.ce = ev.ce;
    out.ci = ev.ci;
    out.measured = true;
    // After a restoration the gradient can be missing: kkt.grad_lag was then formed without it.
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const bool gradient_measured = ev.grad.allFinite();
    if (!gradient_measured) {
        out.d.stationarity = nan;
    }
    if (duals_describe_the_measurement) {
        // The multipliers of this measurement: `finish` compares them with those it returns, which
        // the scaling and sweep_negative_face_prices can change.
        out.duals_measured = true;
        out.lambda_i_at = lambda_i;
        out.z_at = kkt.z;
        // The same at the multipliers as sweep_negative_face_prices leaves them. Only those of the
        // inequality rows change, so grad L changes by Ji^T (swept - lambda_i).
        Vec swept = lambda_i;
        SsnCounters discarded;
        sweep_negative_face_prices(swept, discarded);
        if (discarded.ssn_sign_swept > 0 && ev.Ji.rows() == swept.size() &&
            ev.Ji.cols() == kkt.grad_lag.size()) {
            const Vec grad_lag_swept = kkt.grad_lag + ev.Ji.transpose() * (swept - lambda_i);
            const detail::DeclaredDiagnostics ds =
                detail::compute_declared_diagnostics_from_grad_lag(
                    x, swept, kkt.z, grad_lag_swept, ev.ce, ev.ci, lo, up, {}, bound_activity_tol);
            // The bound multipliers that go with them. Not formed without the objective's gradient.
            Vec z_reformed = gradient_measured ? reform_bound_prices(kkt.z, grad_lag_swept, x, lo,
                                                                     up, bound_activity_tol)
                                               : kkt.z;
            const detail::DeclaredDiagnostics dr =
                detail::compute_declared_diagnostics_from_grad_lag(x, swept, z_reformed,
                                                                   grad_lag_swept, ev.ce, ev.ci, lo,
                                                                   up, {}, bound_activity_tol);
            out.swept_measured = true;
            out.lambda_i_swept_at = std::move(swept);
            out.stationarity_swept = gradient_measured ? ds.stationarity : nan;
            out.complementarity_swept = ds.complementarity;
            out.z_reformed = std::move(z_reformed);
            out.stationarity_reformed = gradient_measured ? dr.stationarity : nan;
            out.complementarity_reformed = dr.complementarity;
        }
    } else {
        // The multipliers were replaced since: what reads them is not measured, the rest is.
        out.d.stationarity = std::numeric_limits<double>::quiet_NaN();
        out.d.complementarity = std::numeric_limits<double>::quiet_NaN();
    }
    return out;
}

NlpEval eval_nlp(const NlpModel &model, const Vec &x) {
    const Index n = model.n();
    if (x.size() != n) {
        throw std::invalid_argument(
            fmt::format("eval_nlp: x has size {}, expected {} (= model.n())", x.size(), n));
    }
    NlpEval ev;
    ev.f = model.eval_f(x);
    model.eval_grad_in_place(x, ev.grad);
    if (ev.grad.size() != n) {
        throw std::invalid_argument(
            fmt::format("eval_nlp: model.eval_grad returned size {}, expected {} (= model.n())",
                        ev.grad.size(), n));
    }
    ev.all_finite = std::isfinite(ev.f) && ev.grad.allFinite();

    if (model.me() > 0) {
        model.eval_ce_in_place(x, ev.ce);
        if (ev.ce.size() != model.me()) {
            throw std::invalid_argument(
                fmt::format("eval_nlp: model.eval_ce returned size {}, expected {} (= model.me())",
                            ev.ce.size(), model.me()));
        }
        model.eval_jac_e_in_place(x, ev.Je);
        if (ev.Je.rows() != model.me() || ev.Je.cols() != n) {
            throw std::invalid_argument(
                fmt::format("eval_nlp: model.eval_jac_e returned a {}x{} matrix, expected {}x{} "
                            "(= model.me() x model.n())",
                            ev.Je.rows(), ev.Je.cols(), model.me(), n));
        }
        ev.all_finite = ev.all_finite && ev.ce.allFinite();
    } else {
        ev.ce = Vec(0);
        ev.Je = Eigen::SparseMatrix<double, Eigen::RowMajor>(0, n);
    }
    if (model.mi() > 0) {
        model.eval_ci_in_place(x, ev.ci);
        if (ev.ci.size() != model.mi()) {
            throw std::invalid_argument(
                fmt::format("eval_nlp: model.eval_ci returned size {}, expected {} (= model.mi())",
                            ev.ci.size(), model.mi()));
        }
        model.eval_jac_i_in_place(x, ev.Ji);
        if (ev.Ji.rows() != model.mi() || ev.Ji.cols() != n) {
            throw std::invalid_argument(
                fmt::format("eval_nlp: model.eval_jac_i returned a {}x{} matrix, expected {}x{} "
                            "(= model.mi() x model.n())",
                            ev.Ji.rows(), ev.Ji.cols(), model.mi(), n));
        }
        ev.all_finite = ev.all_finite && ev.ci.allFinite();
    } else {
        ev.ci = Vec(0);
        ev.Ji = Eigen::SparseMatrix<double, Eigen::RowMajor>(0, n);
    }
    return ev;
}

NlpEval eval_nlp_values(const NlpModel &model, const Vec &x) {
    const Index n = model.n();
    if (x.size() != n) {
        throw std::invalid_argument(
            fmt::format("eval_nlp_values: x has size {}, expected {} (= model.n())", x.size(), n));
    }
    NlpEval ev;
    model.eval_values(x, ev.f, ev.ce, ev.ci);
    // A block of the wrong size would be read out of bounds later.
    if (ev.ce.size() != model.me()) {
        throw std::invalid_argument(
            fmt::format("eval_nlp_values: model.eval_values returned cE of size {}, expected {} "
                        "(= model.me())",
                        ev.ce.size(), model.me()));
    }
    if (ev.ci.size() != model.mi()) {
        throw std::invalid_argument(
            fmt::format("eval_nlp_values: model.eval_values returned cI of size {}, expected {} "
                        "(= model.mi())",
                        ev.ci.size(), model.mi()));
    }
    ev.all_finite = std::isfinite(ev.f) && ev.ce.allFinite() && ev.ci.allFinite();
    ev.grad = Vec::Zero(n);
    ev.Je = Eigen::SparseMatrix<double, Eigen::RowMajor>(model.me(), n);
    ev.Ji = Eigen::SparseMatrix<double, Eigen::RowMajor>(model.mi(), n);
    return ev;
}

void upgrade_to_full(const NlpModel &model, const Vec &x, NlpEval &ev) {
    const Index n = model.n();
    model.eval_grad_in_place(x, ev.grad);
    if (ev.grad.size() != n) {
        throw std::invalid_argument(fmt::format(
            "upgrade_to_full: model.eval_grad returned size {}, expected {} (= model.n())",
            ev.grad.size(), n));
    }
    if (model.me() > 0) {
        model.eval_jac_e_in_place(x, ev.Je);
        if (ev.Je.rows() != model.me() || ev.Je.cols() != n) {
            throw std::invalid_argument(fmt::format(
                "upgrade_to_full: model.eval_jac_e returned a {}x{} matrix, expected {}x{} "
                "(= model.me() x model.n())",
                ev.Je.rows(), ev.Je.cols(), model.me(), n));
        }
    }
    if (model.mi() > 0) {
        model.eval_jac_i_in_place(x, ev.Ji);
        if (ev.Ji.rows() != model.mi() || ev.Ji.cols() != n) {
            throw std::invalid_argument(fmt::format(
                "upgrade_to_full: model.eval_jac_i returned a {}x{} matrix, expected {}x{} "
                "(= model.mi() x model.n())",
                ev.Ji.rows(), ev.Ji.cols(), model.mi(), n));
        }
    }
    ev.all_finite = ev.all_finite && ev.grad.allFinite();
}

double constraint_violation_l1(const NlpEval &ev) {
    double h = 0.0;
    for (Index i = 0; i < ev.ce.size(); ++i) {
        h += std::abs(ev.ce(i));
    }
    for (Index j = 0; j < ev.ci.size(); ++j) {
        // Not std::max(0.0, v): it returns its first argument when the comparison is false, so a
        // NaN row would count as met. The NaN must reach the test of the step.
        const double v = ev.ci(j);
        h += (v > 0.0 || std::isnan(v)) ? v : 0.0;
    }
    return h;
}

double box_violation_l1(const Vec &x, const Vec &lo, const Vec &up) {
    if (lo.size() != x.size() || up.size() != x.size()) {
        throw std::invalid_argument(
            fmt::format("box_violation_l1: x has size {}, the box {} / {}; all three must agree",
                        x.size(), lo.size(), up.size()));
    }
    double b = 0.0;
    for (Index i = 0; i < x.size(); ++i) {
        // Not std::max(0.0, .), so that a NaN in x stays (constraint_violation_l1).
        const double below = lo(i) - x(i);
        const double above = x(i) - up(i);
        b += (below > 0.0 || std::isnan(below)) ? below : 0.0;
        b += (above > 0.0) ? above : 0.0;
    }
    return b;
}

double bound_stationarity(double gradient, bool at_lower, bool at_upper) {
    return at_lower && at_upper ? 0.0
           : at_lower           ? std::max(0.0, -gradient)
           : at_upper           ? std::max(0.0, gradient)
                                : std::abs(gradient);
}

// Both overloads of evaluate_kkt_over. `tol_of(i)`: within which distance variable i counts as at a
// bound.
template <typename TolOf>
static SqpKkt evaluate_kkt_over_impl(Index n, Index me, Index mi, const Vec &lo, const Vec &up,
                                     const NlpEval &ev, const Vec &x, const Vec &lambda_e,
                                     const Vec &lambda_i, const TolOf &tol_of) {
    if (x.size() != n) {
        throw std::invalid_argument(
            fmt::format("evaluate_kkt: x has size {}, expected {} (= model.n())", x.size(), n));
    }
    if (lambda_e.size() != me || lambda_i.size() != mi) {
        throw std::invalid_argument(
            fmt::format("evaluate_kkt: multipliers sized ({}, {}), expected ({}, {})",
                        lambda_e.size(), lambda_i.size(), me, mi));
    }

    SqpKkt out;
    out.grad_lag = ev.grad;
    if (me > 0) {
        out.grad_lag += ev.Je.transpose() * lambda_e;
    }
    if (mi > 0) {
        out.grad_lag += ev.Ji.transpose() * lambda_i;
    }
    out.z = Vec::Zero(n);

    // The multipliers are asked themselves: a non-finite one on a row with slack 0, or with an
    // empty Jacobian row, could vanish in a std::max and read as converged.
    out.finite = ev.all_finite && x.allFinite() && out.grad_lag.allFinite() &&
                 lambda_e.allFinite() && lambda_i.allFinite();
    if (!out.finite) {
        const double nan = std::numeric_limits<double>::quiet_NaN();
        out.stationarity = nan;
        out.feasibility = nan;
        out.complementarity = nan;
        out.row_complementarity = nan;
        out.bound_complementarity = nan;
        out.dual_sign = nan;
        return out;
    }

    out.bound_products = Vec::Zero(n);
    for (Index i = 0; i < n; ++i) {
        const double bound_tol = tol_of(i);
        const bool at_lower = (x(i) - lo(i)) <= bound_tol;
        const bool at_upper = (up(i) - x(i)) <= bound_tol;
        const double g = out.grad_lag(i);
        // Where both bounds are active `s` is 0: the multiplier may have either sign.
        const double s = bound_stationarity(g, at_lower, at_upper);
        if (at_lower || at_upper) {
            out.z(i) = g;
        }
        out.stationarity = std::max(out.stationarity, s);
        // The test above asks only for the right sign of a bound's multiplier; multiplier times
        // distance is taken here.
        out.bound_products(i) = bound_price_product(g, x(i), lo(i), up(i), at_lower, at_upper);
        out.bound_complementarity = std::max(out.bound_complementarity, out.bound_products(i));
    }

    if (me > 0) {
        out.feasibility = std::max(out.feasibility, ev.ce.lpNorm<Eigen::Infinity>());
    }
    for (Index j = 0; j < mi; ++j) {
        out.feasibility = std::max(out.feasibility, std::max(0.0, ev.ci(j)));
        // One-sided: |lambda_j| * max(0, -cI_j(x)), which is 0 for a violated row. A violation
        // counts once, as infeasibility, and is not multiplied by the multiplier as well.
        // A constraint with two sides is two of these rows. Equality rows have no such condition;
        // that of the bounds is in `bound_products`.
        const double feasible_slack = ev.ci(j) < 0.0 ? -ev.ci(j) : 0.0;
        out.row_complementarity =
            std::max(out.row_complementarity, std::abs(lambda_i(j)) * feasible_slack);
        // The wrong sign of a multiplier, in the units of stationarity: the most that it can change
        // an entry of grad L, |lambda_j^-| * ||grad cI_j||_inf, and at least its own size.
        if (lambda_i(j) < 0.0) {
            double row_inf = 0.0;
            for (Eigen::SparseMatrix<double, Eigen::RowMajor>::InnerIterator it(ev.Ji, j); it;
                 ++it) {
                row_inf = std::max(row_inf, std::abs(it.value()));
            }
            out.dual_sign = std::max(out.dual_sign, -lambda_i(j) * std::max(1.0, row_inf));
        }
    }
    for (Index i = 0; i < n; ++i) {
        out.feasibility = std::max(out.feasibility, std::max(0.0, lo(i) - x(i)));
        out.feasibility = std::max(out.feasibility, std::max(0.0, x(i) - up(i)));
    }
    out.complementarity = std::max(out.row_complementarity, out.bound_complementarity);
    return out;
}

bool may_leave_again(double f, const LeftIterate &left) {
    return f < left.f && f <= left.f - kFunnelSigma * left.fall;
}

std::string end_clause(const EndCheckCounts &end, SolveStatus status) {
    std::string clause;
    if (status != SolveStatus::kOptimal) {
        if (end.f_left_behind) {
            clause = fmt::format(
                "the solve had an optimal end with the objective {:.10g}, went on from it because "
                "{} there, and has reached feasible points with a lower objective since",
                *end.f_left_behind, kWayDownFound);
            if (end.still_falling) {
                clause += "; the objective was still falling";
            }
        }
        return clause;
    }
    switch (end.word) {
    case EndWord::kNotAsked:
    case EndWord::kDiagonalNotAsked:
    case EndWord::kGoesOn:
        return clause;
    case EndWord::kQpPassed:
        return end.unproved ? "second order passed a test in double precision, not proved" : clause;
    case EndWord::kNotVerified:
        clause = "second order not verified";
        break;
    case EndWord::kNotEvaluated:
        clause = "second order not verified: the Hessian could not be evaluated at the final point";
        break;
    case EndWord::kWayDownLeft:
        clause = fmt::format("second order not verified: {} at the final point", kWayDownFound) +
                 ", so the point may be no local minimizer";
        break;
    }
    if (end.kept_end_returned) {
        clause += "; the solve went on from this point and found no better end, so the last row of "
                  "the history is another point";
    }
    return clause;
}

SqpKkt evaluate_kkt_over(Index n, Index me, Index mi, const Vec &lo, const Vec &up,
                         const NlpEval &ev, const Vec &x, const Vec &lambda_e, const Vec &lambda_i,
                         double bound_tol) {
    return evaluate_kkt_over_impl(n, me, mi, lo, up, ev, x, lambda_e, lambda_i,
                                  [bound_tol](Index) { return bound_tol; });
}

SqpKkt evaluate_kkt_over(Index n, Index me, Index mi, const Vec &lo, const Vec &up,
                         const NlpEval &ev, const Vec &x, const Vec &lambda_e, const Vec &lambda_i,
                         const Vec &bound_tol) {
    if (bound_tol.size() != n) {
        throw std::invalid_argument(fmt::format(
            "evaluate_kkt: bound_tol has size {}, expected {} (= model.n())", bound_tol.size(), n));
    }
    return evaluate_kkt_over_impl(n, me, mi, lo, up, ev, x, lambda_e, lambda_i,
                                  [&bound_tol](Index i) { return bound_tol(i); });
}

double caller_unit_stationarity(const SqpKkt &k, const Vec &x, const Vec &lo, const Vec &up,
                                double bound_tol, const Vec &per_var_tol, double obj,
                                const Vec &d) {
    if (!k.finite || k.grad_lag.size() != x.size() || d.size() != x.size() ||
        lo.size() != x.size() || up.size() != x.size()) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    double out = 0.0;
    for (Index i = 0; i < x.size(); ++i) {
        const double tol = engine_activity_tolerance(
            per_var_tol.size() == x.size() ? per_var_tol(i) : bound_tol, d(i));
        const bool at_lower = (x(i) - lo(i)) <= tol;
        const bool at_upper = (up(i) - x(i)) <= tol;
        const double s = bound_stationarity(k.grad_lag(i), at_lower, at_upper);
        out = std::max(out, s / (obj * d(i)));
    }
    return out;
}

CallerStationarityVerdict caller_stationarity_guard(const MeasuredPoint &point, const Vec &lo,
                                                    const Vec &up, double bound_tol,
                                                    const Vec &per_var_tol, double obj,
                                                    const Vec &d, double tol) {
    const SqpKkt &kkt = point.kkt;
    const NlpEval &ev = point.ev;
    const Vec &lambda_e = point.lambda_e;
    const Vec &lambda_i = point.lambda_i;
    const Vec &x = point.x;
    CallerStationarityVerdict out;
    const Index n = x.size();
    // What cannot be read is not accepted: a NaN or infinite tolerance could accept anything, and a
    // NaN multiplier on a row without entries would not show in the sum. Infinite bounds are legal.
    if (!kkt.finite || kkt.grad_lag.size() != n || ev.grad.size() != n || d.size() != n ||
        lo.size() != n || up.size() != n || ev.Je.cols() != n || ev.Ji.cols() != n ||
        ev.Je.rows() != lambda_e.size() || ev.Ji.rows() != lambda_i.size() || !(obj > 0.0) ||
        !std::isfinite(obj) || !(tol > 0.0) || !std::isfinite(tol) || !(bound_tol > 0.0) ||
        !std::isfinite(bound_tol) || (per_var_tol.size() != 0 && per_var_tol.size() != n) ||
        !(per_var_tol.array() > 0.0).all() || !per_var_tol.allFinite() ||
        !(d.array() > 0.0).all() || !d.allFinite() || !lambda_e.allFinite() ||
        !lambda_i.allFinite() || !x.allFinite() || lo.hasNaN() || up.hasNaN() ||
        !kkt.grad_lag.allFinite()) {
        out.measure = std::numeric_limits<double>::quiet_NaN();
        out.bound_product = std::numeric_limits<double>::quiet_NaN();
        return out;
    }
    out.bound_products = Vec::Zero(n);
    for (Index j = 0; j < n; ++j) {
        const double act =
            engine_activity_tolerance(per_var_tol.size() == n ? per_var_tol(j) : bound_tol, d(j));
        out.bound_products(j) = bound_price_product(kkt.grad_lag(j), x(j), lo(j), up(j),
                                                    (x(j) - lo(j)) <= act, (up(j) - x(j)) <= act);
        out.bound_product = std::max(out.bound_product, out.bound_products(j));
    }
    bool accepted = true;
    for (Index j = 0; j < n; ++j) {
        // The distance is meant in the caller's units: x - l = d_j (x~ - l~).
        const double act =
            engine_activity_tolerance(per_var_tol.size() == n ? per_var_tol(j) : bound_tol, d(j));
        const bool at_lower = (x(j) - lo(j)) <= act;
        const bool at_upper = (up(j) - x(j)) <= act;
        const double s = bound_stationarity(kkt.grad_lag(j), at_lower, at_upper);
        // A residual in the caller's units times obj * d_j is one of the scaled problem.
        const double unit = obj * d(j);
        // Nor is anything accepted where the limit itself is not finite.
        if (!(unit > 0.0) || !std::isfinite(tol * unit) || !std::isfinite(act)) {
            out.measure = std::numeric_limits<double>::quiet_NaN();
            out.worst = j;
            out.accepted = false;
            return out;
        }
        if (s > tol * unit) {
            accepted = false;
        }
        const double m = s == 0.0 ? 0.0 : s / unit;
        if (out.worst < 0 || m > out.measure) {
            out.measure = m;
            out.worst = j;
        }
    }
    out.accepted = accepted;
    return out;
}

bool guard_x_stationary(const Vec &x, const Vec &x_prev) {
    if (x.size() != x_prev.size()) {
        return false;
    }
    for (Index j = 0; j < x.size(); ++j) {
        const double level = kGuardStasisRoundingFactor * std::numeric_limits<double>::epsilon() *
                             std::max(1.0, std::abs(x(j)));
        if (!(std::abs(x(j) - x_prev(j)) <= level)) {
            return false;
        }
    }
    return true;
}

std::optional<std::pair<Vec, Vec>>
polish_stationarity_multipliers(const MeasuredPoint &point, const Vec &lo, const Vec &up,
                                double bound_tol, const Vec &per_var_tol, double obj, const Vec &d,
                                int threads, hven::linear::DensePolicy dense, Index *factorizations,
                                bool sign_screen) {
    const SqpKkt &kkt = point.kkt;
    const NlpEval &ev = point.ev;
    const Vec &lambda_e = point.lambda_e;
    const Vec &lambda_i = point.lambda_i;
    const Vec &x = point.x;
    const Index n = x.size();
    const Index me = lambda_e.size();
    const Index mi = lambda_i.size();
    // The same inputs as in caller_stationarity_guard; what cannot be read gives no proposal.
    if (!kkt.finite || kkt.grad_lag.size() != n || ev.grad.size() != n || d.size() != n ||
        lo.size() != n || up.size() != n || ev.Je.cols() != n || ev.Ji.cols() != n ||
        ev.Je.rows() != me || ev.Ji.rows() != mi || !(obj > 0.0) || !std::isfinite(obj) ||
        !(bound_tol > 0.0) || !std::isfinite(bound_tol) ||
        (per_var_tol.size() != 0 && per_var_tol.size() != n) ||
        !(per_var_tol.array() > 0.0).all() || !per_var_tol.allFinite() ||
        !(d.array() > 0.0).all() || !d.allFinite() || !lambda_e.allFinite() ||
        !lambda_i.allFinite() || !x.allFinite() || lo.hasNaN() || up.hasNaN() ||
        !kkt.grad_lag.allFinite() || !ev.grad.allFinite()) {
        return std::nullopt;
    }
    // The variables away from their bounds, and their weights. At a bound the residual is the
    // bound's multiplier, and the new measurement judges it.
    std::vector<Index> free_pos(static_cast<std::size_t>(n), -1);
    std::vector<double> weight;
    std::vector<Index> free_cols;
    for (Index j = 0; j < n; ++j) {
        const double act =
            engine_activity_tolerance(per_var_tol.size() == n ? per_var_tol(j) : bound_tol, d(j));
        if ((x(j) - lo(j)) <= act || (up(j) - x(j)) <= act) {
            continue;
        }
        // 1 / min(1, obj d_j): the stricter of the engine's test and that in the caller's units.
        const double scale = std::min(1.0, obj * d(j));
        if (!(scale > 0.0) || !std::isfinite(scale)) {
            return std::nullopt;
        }
        free_pos[static_cast<std::size_t>(j)] = static_cast<Index>(free_cols.size());
        free_cols.push_back(j);
        weight.push_back(1.0 / scale);
    }
    // The rows whose multipliers move: the equality rows, and the inequality rows with a positive
    // one.
    std::vector<Index> rows; // < me: equality row; >= me: inequality row (index - me)
    for (Index i = 0; i < me; ++i) {
        rows.push_back(i);
    }
    for (Index i = 0; i < mi; ++i) {
        if (lambda_i(i) > 0.0) {
            rows.push_back(me + i);
        }
    }
    const Index nf = static_cast<Index>(free_cols.size());
    const Index nu = static_cast<Index>(rows.size());
    if (nf == 0 || nu == 0) {
        return std::nullopt;
    }
    // M = W J~_U' on the free components, each column (row of U) divided by its computed 2-norm
    // unless that is 0.
    std::vector<Eigen::Triplet<double>> mt;
    Vec dscale = Vec::Ones(nu);
    for (Index u = 0; u < nu; ++u) {
        const Index r = rows[static_cast<std::size_t>(u)];
        const SpMatRM &J = r < me ? ev.Je : ev.Ji;
        const Index row = r < me ? r : r - me;
        const std::size_t first = mt.size();
        double sq = 0.0;
        for (SpMatRM::InnerIterator it(J, row); it; ++it) {
            const Index f = free_pos[static_cast<std::size_t>(it.col())];
            if (f < 0) {
                continue;
            }
            const double v = weight[static_cast<std::size_t>(f)] * it.value();
            sq += v * v;
            mt.emplace_back(f, u, v);
        }
        const double nrm = std::sqrt(sq);
        if (nrm > 0.0 && std::isfinite(nrm)) {
            dscale(u) = 1.0 / nrm;
            for (std::size_t k = first; k < mt.size(); ++k) {
                mt[k] = Eigen::Triplet<double>(mt[k].row(), mt[k].col(), mt[k].value() / nrm);
            }
        } else if (!std::isfinite(nrm)) {
            return std::nullopt;
        }
    }
    Eigen::SparseMatrix<double> M(nf, nu);
    M.setFromTriplets(mt.begin(), mt.end());
    M.makeCompressed();
    Vec b(nf);
    for (Index f = 0; f < nf; ++f) {
        b(f) = -weight[static_cast<std::size_t>(f)] *
               kkt.grad_lag(free_cols[static_cast<std::size_t>(f)]);
    }
    if (!b.allFinite()) {
        return std::nullopt;
    }
    // K = [[I, M], [M', -delta^2 I]], upper triangle, every diagonal present.
    const Index N = nf + nu;
    std::vector<Eigen::Triplet<double>> kt;
    kt.reserve(mt.size() + static_cast<std::size_t>(N));
    for (Index f = 0; f < nf; ++f) {
        kt.emplace_back(f, f, 1.0);
    }
    for (const auto &t : mt) {
        kt.emplace_back(t.row(), nf + t.col(), t.value());
    }
    for (Index u = 0; u < nu; ++u) {
        kt.emplace_back(nf + u, nf + u, -kStationarityPolishDelta * kStationarityPolishDelta);
    }
    SpMatRM K(N, N);
    K.setFromTriplets(kt.begin(), kt.end());
    K.makeCompressed();
    hven::linear::SymmetricFactor factor(sqp_kkt_options(threads, dense));
    Vec sres = Vec::Zero(nf);
    Vec yhat = Vec::Zero(nu);
    Vec rhs(N);
    Vec sol(N);
    // One guard around all of it, as a backend can fail by a status or by a BackendError. This only
    // proposes multipliers: a failure gives no proposal and does not end the solve.
    try {
        factor.analyze(K);
        if (factorizations != nullptr) {
            ++*factorizations; // counted whether or not it succeeds
        }
        if (factor.factorize(K).status != hven::linear::FactorizeOutcome::Status::kOk) {
            return std::nullopt;
        }
        for (int k = 0; k <= kStationarityPolishRefinementSteps; ++k) {
            rhs.head(nf) = b - sres - M * yhat;
            rhs.tail(nu) = -(M.transpose() * sres);
            // trace: qp.mode silent -- the multiplier polish's least squares, not a QP kernel.
            factor.solve(rhs, sol);
            if (!sol.allFinite()) {
                return std::nullopt;
            }
            sres += sol.head(nf);
            yhat += sol.tail(nu);
        }
    } catch (const std::exception &) {
        return std::nullopt;
    }
    Vec le = lambda_e;
    Vec li = lambda_i;
    for (Index u = 0; u < nu; ++u) {
        const Index r = rows[static_cast<std::size_t>(u)];
        const double step = dscale(u) * yhat(u);
        if (r < me) {
            le(r) += step;
        } else {
            li(r - me) += step;
        }
    }
    // With `sign_screen` a negative multiplier is no candidate: sweep_negative_face_prices would
    // set it to 0.
    if (!le.allFinite() || !li.allFinite() || (sign_screen && mi > 0 && (li.array() < 0.0).any())) {
        return std::nullopt;
    }
    return std::make_pair(std::move(le), std::move(li));
}

// The largest |ce| and positive ci; NaN where an entry is NaN (a comparison would pass over it).
double largest_miss(const Vec &ce, const Vec &ci) {
    double worst = 0.0;
    for (Index i = 0; i < ce.size(); ++i) {
        worst = std::abs(ce(i)) <= worst ? worst : std::abs(ce(i));
    }
    for (Index i = 0; i < ci.size(); ++i) {
        worst = ci(i) <= worst ? worst : ci(i);
    }
    return ce.hasNaN() || ci.hasNaN() ? std::numeric_limits<double>::quiet_NaN() : worst;
}

std::optional<std::pair<Vec, Vec>>
hessian_free_multipliers(const NlpEval &ev, const Vec &x, const Vec &lo, const Vec &up,
                         double bound_tol, const Vec &per_var_tol, double obj, const Vec &d,
                         double near_active_tol, int threads, hven::linear::DensePolicy dense,
                         const std::function<SqpKkt(const Vec &, const Vec &)> &measure,
                         Index *factorizations) {
    const Index me = ev.ce.size();
    const Index mi = ev.ci.size();
    if (!ev.all_finite || !(near_active_tol >= 0.0)) {
        return std::nullopt;
    }
    // The seed chooses the rows: polish_stationarity_multipliers moves the multipliers of the
    // equality rows and of the inequality rows that have a positive one, and solves for them by
    // least squares.
    const Vec seed_e = Vec::Zero(me);
    Vec seed_i = Vec::Zero(mi);
    for (Index j = 0; j < mi; ++j) {
        if (ev.ci(j) >= -near_active_tol) {
            seed_i(j) = 1.0;
        }
    }
    for (int pass = 0; pass <= kHessianFreeMultiplierPasses; ++pass) {
        // No row: all multipliers are 0, without a factorization.
        if (me == 0 && !(seed_i.array() > 0.0).any()) {
            return std::make_pair(Vec(Vec::Zero(me)), Vec(Vec::Zero(mi)));
        }
        const SqpKkt k = measure(seed_e, seed_i);
        auto cand = polish_stationarity_multipliers({x, seed_e, seed_i, ev, k}, lo, up, bound_tol,
                                                    per_var_tol, obj, d, threads, dense,
                                                    factorizations, /*sign_screen=*/false);
        if (!cand) {
            return std::nullopt;
        }
        bool dropped = false;
        for (Index j = 0; j < mi; ++j) {
            if (cand->second(j) < 0.0) {
                seed_i(j) = 0.0; // negative: the row leaves the set
                dropped = true;
            }
        }
        if (!dropped) {
            return cand;
        }
    }
    return std::nullopt;
}

// As the options check `common.infinite_bound`; for the functions that take a model directly.
void require_infinite_bound(double infinite_bound, const char *who) {
    if (!(infinite_bound > 0.0)) {
        throw std::invalid_argument(fmt::format(
            "{}: infinite_bound must be > 0 (kInfinity is legal), got {}", who, infinite_bound));
    }
}

SqpKkt evaluate_kkt(const NlpModel &model, const NlpEval &ev, const Vec &x, const Vec &lambda_e,
                    const Vec &lambda_i, double bound_tol, double infinite_bound) {
    require_infinite_bound(infinite_bound, "evaluate_kkt");
    Vec lower = model.lower();
    Vec upper = model.upper();
    detail::normalize_bounds(lower, infinite_bound);
    detail::normalize_bounds(upper, infinite_bound);
    return detail::evaluate_kkt_over(model.n(), model.me(), model.mi(), lower, upper, ev, x,
                                     lambda_e, lambda_i, bound_tol);
}

SqpKkt evaluate_kkt(const NlpModel &model, const Vec &x, const Vec &lambda_e, const Vec &lambda_i,
                    double bound_tol, double infinite_bound) {
    require_infinite_bound(infinite_bound, "evaluate_kkt");
    return evaluate_kkt(model, eval_nlp(model, x), x, lambda_e, lambda_i, bound_tol,
                        infinite_bound);
}

double predicted_decrease(const QpProblem &qp, const Vec &p) {
    if (p.size() != qp.n()) {
        throw std::invalid_argument(fmt::format(
            "predicted_decrease: p has size {}, expected {} (= qp.n())", p.size(), qp.n()));
    }
    const double linear = qp.g.dot(p);
    const double quadratic = p.dot(qp.H.template selfadjointView<Eigen::Upper>() * p);
    return -(linear + 0.5 * quadratic);
}

SqpKkt evaluate_kkt(const AssemblyEvalSeam &seam, const NlpEval &ev, const Vec &x,
                    const Vec &lambda_e, const Vec &lambda_i, double bound_tol) {
    return detail::evaluate_kkt_over(seam.n(), seam.me(), seam.mi(), seam.lower(), seam.upper(), ev,
                                     x, lambda_e, lambda_i, bound_tol);
}

SqpKkt SqpSolverImpl::measure_kkt(const AssemblyEvalSeam &seam, const NlpEval &ev, const Vec &x,
                                  const Vec &lambda_e, const Vec &lambda_i) const {
    SqpKkt k =
        phase_.bound_tol.size() == 0
            ? evaluate_kkt(seam, ev, x, lambda_e, lambda_i, opts_.common.feasibility_tol)
            : detail::evaluate_kkt_over(seam.n(), seam.me(), seam.mi(), seam.lower(), seam.upper(),
                                        ev, x, lambda_e, lambda_i, phase_.bound_tol);
    // The sign test reads the caller's units. In a scaled solve J~ = R J D and lambda~ = obj lambda
    // / r, so the value of evaluate_kkt differs by r, obj and the column factors.
    if (k.finite && (seam.scaling().active || column_units_ != nullptr)) {
        const detail::ProblemScaling &sc = seam.scaling();
        detail::DualSignUnits u;
        u.ji = &ev.Ji;
        u.ineq_rows = sc.active ? &sc.ineq_rows : nullptr;
        u.obj = sc.active ? sc.obj : 1.0;
        u.cols = column_units_;
        k.dual_sign = detail::caller_dual_sign(u, lambda_i, Vec(), {});
    }
    k.limits = opts_.common.optimality_tol;
    if (k.finite && experimental_.relative_optimality_test) {
        // In the caller's units. A NaN stays: then only the absolute limit holds.
        const detail::ProblemScaling &sc = seam.scaling();
        const double obj = sc.active ? sc.obj : 1.0;
        double largest = 0.0;
        const auto see = [&](const Vec &price, const auto &unit) {
            for (Index i = 0; i < price.size() && !std::isnan(largest); ++i) {
                const double size = std::abs(price(i)) * unit(i) / obj;
                largest = size <= largest ? largest : size;
            }
        };
        see(lambda_e, [&](Index i) { return sc.active ? sc.eq_rows(i) : 1.0; });
        see(lambda_i, [&](Index i) { return sc.active ? sc.ineq_rows(i) : 1.0; });
        see(k.z, [&](Index j) { return column_units_ ? 1.0 / (*column_units_)(j) : 1.0; });
        k.limits = optimality_limits(largest);
    }
    return k;
}

detail::OptimalityLimits SqpSolverImpl::optimality_limits(double largest_price) const noexcept {
    return experimental_.relative_optimality_test && !is_restoration_sub_driver_
               ? detail::relative_optimality_limits(opts_.common.optimality_tol, largest_price)
               : detail::OptimalityLimits(opts_.common.optimality_tol);
}

// From the blocks of the engine, as SolveResult::lambda is filled after the last check.
double largest_price(const SqpResult &r) {
    const auto &rows = detail::engine_rows(r);
    double largest = 0.0;
    for (const Vec *price : {&rows.lambda_e, &rows.lambda_i, &r.z}) {
        if (!price->allFinite()) {
            return std::numeric_limits<double>::quiet_NaN();
        }
        largest = std::max(largest, price->size() > 0 ? price->lpNorm<Eigen::Infinity>() : 0.0);
    }
    return largest;
}

std::string SqpSolverImpl::relative_test_clause(const SqpResult &result) const {
    const double tol = opts_.common.optimality_tol;
    if (result.status != SolveStatus::kOptimal || !experimental_.relative_optimality_test ||
        (result.stationarity <= tol && result.convergence.complementarity <= tol &&
         finish_record_.absolute_at_cut)) {
        return {};
    }
    return fmt::format("optimality_tol is met relative to the largest multiplier, {:.3g}, not "
                       "absolutely (sqp.relative_optimality_test)",
                       largest_price(result));
}

bool SqpSolverImpl::feasible_point_held() const noexcept {
    return judge_ != nullptr && judge_->held();
}

bool project_onto_subproblem_box(const QpProblem &qp, double window, Vec &x) {
    bool moved = false;
    for (Index i = 0; i < qp.n(); ++i) {
        double lo = qp.lower(i);
        double hi = qp.upper(i);
        // The trust region around the step 0, moved into the box, as the active-set engine has it
        // for a seed with x = 0. Where region and box have no common point only the box counts.
        const double c = std::clamp(0.0, std::min(lo, hi), std::max(lo, hi));
        const double wlo = std::max(lo, c - window);
        const double whi = std::min(hi, c + window);
        if (wlo <= whi) {
            lo = wlo;
            hi = whi;
        }
        const double xi = std::clamp(x(i), lo, hi);
        if (xi != x(i)) {
            x(i) = xi;
            moved = true;
        }
    }
    return moved;
}

detail::BoxProjectedStep project_step_onto_box(const Vec &x, const Vec &lo, const Vec &up, Vec &p,
                                               Vec &x_trial) {
    const Index n = x.size();
    if (lo.size() != n || up.size() != n || p.size() != n) {
        throw std::invalid_argument(
            fmt::format("project_step_onto_box: x has size {}, lo {}, up {}, p {}; all must match",
                        n, lo.size(), up.size(), p.size()));
    }
    BoxProjectedStep out;
    double p_inf = 0.0;
    double change_inf = 0.0;
    x_trial.resize(n);
    for (Index i = 0; i < n; ++i) {
        const double pi = p(i);
        p_inf = std::max(p_inf, std::abs(pi));
        // Comparisons and not std::clamp, so that a NaN step stays as it is, for the caller to
        // find.
        const double room_lo = lo(i) - x(i);
        const double room_up = up(i) - x(i);
        double q = pi;
        int clamped = 0;
        if (q < room_lo) {
            q = room_lo;
            clamped = -1;
        }
        if (q > room_up) {
            q = room_up;
            clamped = 1;
        }
        double xt = x(i) + q;
        if (clamped < 0 || xt < lo(i)) {
            xt = lo(i);
        }
        if (clamped > 0 || xt > up(i)) {
            xt = up(i);
        }
        if (clamped != 0) {
            out.step_changed = true;
            change_inf = std::max(change_inf, std::abs(pi - q));
            p(i) = q;
        }
        if (xt != x(i) + q && !std::isnan(q)) {
            out.point_changed = true;
        }
        x_trial(i) = xt;
    }
    out.point_changed = out.point_changed || out.step_changed;
    out.relative_change = out.step_changed && p_inf > 0.0 ? change_inf / p_inf : 0.0;
    return out;
}

// Whether the bound that `b` names is the caller's step limit; `s` as in `step_limit_sides`.
static bool bound_is_step_limit(BoundState b, std::uint8_t s) {
    return (b == BoundState::kAtLower && (s & 1)) || (b == BoundState::kAtUpper && (s & 2));
}

// Whether any `tr_active` will be set once release_step_limit_pins has run. `qs` is not changed.
bool region_limited_after_pins(const QpSolution &qs, const std::vector<std::uint8_t> &sides) {
    const bool any_tr =
        std::any_of(qs.tr_active.begin(), qs.tr_active.end(), [](bool b) { return b; });
    const std::size_t n = sides.size();
    if (n == 0 || qs.bound_state.size() != n || static_cast<std::size_t>(qs.z.size()) != n) {
        return any_tr;
    }
    if (qs.tr_active.size() == n && any_tr) {
        return true;
    }
    for (std::size_t j = 0; j < n; ++j) {
        if (bound_is_step_limit(qs.bound_state[j], sides[j])) {
            return true;
        }
    }
    return false;
}

// The caller's step limit is not a bound of the problem. A variable that the engine has marked
// `kAtLower` or `kAtUpper` at it is marked like one at the trust region: free, without a
// multiplier, `tr_active` set. So the warm start does not take it for one at its bound. Returns
// whether there was one. A variable marked `kFixed` is left as it is, also where the limit is one
// of its two equal bounds.
bool release_step_limit_pins(QpSolution &qs, const std::vector<std::uint8_t> &sides) {
    const std::size_t n = sides.size();
    if (n == 0 || qs.bound_state.size() != n || static_cast<std::size_t>(qs.z.size()) != n) {
        return false;
    }
    if (qs.tr_active.size() != n) {
        qs.tr_active.assign(n, false);
    }
    bool released = false;
    for (std::size_t j = 0; j < n; ++j) {
        if (bound_is_step_limit(qs.bound_state[j], sides[j])) {
            qs.bound_state[j] = BoundState::kFree;
            qs.z(static_cast<Index>(j)) = 0.0;
            qs.tr_active[j] = true;
            released = true;
        }
    }
    return released;
}

// Whether the step of `qs`, not limited by the region, is longer than qp_no_motion_tol and its
// projection onto the bounds around x is not. What is left need not be stationary for the
// subproblem with exact bounds, so this is told apart from a zero step of the QP.
bool projection_zeroes_step(const Vec &x, const Vec &lo, const Vec &up, const QpSolution &qs,
                            bool region_limited, double qp_feasibility_tol) {
    if (region_limited || qs.x.size() != x.size() || !qs.x.allFinite()) {
        return false;
    }
    const double raw = qs.x.size() > 0 ? qs.x.lpNorm<Eigen::Infinity>() : 0.0;
    if (raw <= qp_no_motion_tol(qp_feasibility_tol, raw)) {
        return false;
    }
    Vec p = qs.x;
    Vec x_trial;
    if (!detail::project_step_onto_box(x, lo, up, p, x_trial).step_changed) {
        return false;
    }
    const double projected = p.lpNorm<Eigen::Infinity>();
    return projected <= qp_no_motion_tol(qp_feasibility_tol, projected);
}

void sweep_negative_face_prices(Vec &lambda_i, SsnCounters &counters) {
    for (Index j = 0; j < lambda_i.size(); ++j) {
        if (lambda_i(j) < 0.0) {
            counters.ssn_sign_sweep_max = std::max(counters.ssn_sign_sweep_max, -lambda_i(j));
            lambda_i(j) = 0.0;
            ++counters.ssn_sign_swept;
        }
    }
}

// Whether all stored values of a sparse matrix are finite (compressed or not).
bool stored_values_finite(const SpMatRM &m) {
    for (Eigen::Index r = 0; r < m.outerSize(); ++r) {
        for (SpMatRM::InnerIterator it(m, r); it; ++it) {
            if (!std::isfinite(it.value())) {
                return false;
            }
        }
    }
    return true;
}

// NlpEval::all_finite does not speak of the Jacobians; this does.
bool jacobian_values_finite(const NlpEval &ev) {
    return stored_values_finite(ev.Je) && stored_values_finite(ev.Ji);
}

// An EvaluationError of the model at a trial point is treated as a value that is not finite.
// `trial_values` and `trial_full` catch it, and nothing else, count it in
// SolveResult::evaluation_errors and return NaN.

void note_evaluation_error(EvaluationErrors &log, std::string what) {
    ++log.count;
    log.last_message = std::move(what);
}

// The shape eval_nlp_values hands back, every value NaN.
NlpEval unevaluable_bundle(const AssemblyEvalSeam &seam) {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    NlpEval ev;
    ev.f = nan;
    ev.grad = Vec::Constant(seam.n(), nan);
    ev.ce = Vec::Constant(seam.me(), nan);
    ev.ci = Vec::Constant(seam.mi(), nan);
    ev.Je = SpMatRM(seam.me(), seam.n());
    ev.Ji = SpMatRM(seam.mi(), seam.n());
    ev.all_finite = false;
    return ev;
}

const char *nonfinite_value_name(const NlpEval &ev) {
    if (!std::isfinite(ev.f)) {
        return "objective value";
    }
    if (!ev.ce.allFinite() || !ev.ci.allFinite()) {
        return "constraint value";
    }
    if (!ev.grad.allFinite()) {
        return "objective gradient";
    }
    if (!jacobian_values_finite(ev)) {
        return "constraint Jacobian entry";
    }
    return "multiplier-weighted constraint Jacobian";
}

// Whether the model's own values are finite. NlpEval::all_finite leaves out the Jacobians.
bool model_values_finite(const NlpEval &ev) {
    return std::isfinite(ev.f) && ev.ce.allFinite() && ev.ci.allFinite() && ev.grad.allFinite() &&
           jacobian_values_finite(ev);
}

// Counts a full evaluation one of whose values is not finite; `where` completes the message.
void note_nonfinite_values(EvaluationErrors &log, const NlpEval &ev, const char *where) {
    if (!model_values_finite(ev)) {
        note_evaluation_error(log,
                              fmt::format("non-finite {} {}", nonfinite_value_name(ev), where));
    }
}

// The values at a trial point, without derivatives.
NlpEval trial_values(AssemblyEvalSeam &seam, const Vec &x, EvaluationErrors &log) {
    try {
        NlpEval ev = seam.eval_nlp_values(x);
        if (!ev.all_finite) [[unlikely]] {
            note_evaluation_error(log, std::string("non-finite ") + nonfinite_value_name(ev) +
                                           " at a trial point");
            // -inf in an inequality row has the violation 0, so it would not count against the
            // trial. With a NaN objective the StepContext is not finite, which FunnelStrategy and
            // RestorationViolationStrategy reject.
            ev.f = std::numeric_limits<double>::quiet_NaN();
            // No derivative was read, and the zeros in `grad` could be taken for a stationary
            // point.
            ev.grad.setConstant(std::numeric_limits<double>::quiet_NaN());
        }
        return ev;
    } catch (const EvaluationError &e) {
        note_evaluation_error(log, e.what());
        return unevaluable_bundle(seam);
    }
}

// Values and derivatives at a trial point. A failure counts once, thrown or not finite.
NlpEval trial_full(AssemblyEvalSeam &seam, const Vec &x, const Vec &lambda_e, const Vec &lambda_i,
                   EvaluationErrors &log, const char *where) {
    try {
        NlpEval ev = seam.eval_full(x, lambda_e, lambda_i);
        note_nonfinite_values(log, ev, where);
        return ev;
    } catch (const EvaluationError &e) {
        note_evaluation_error(log, e.what());
        return unevaluable_bundle(seam);
    }
}

// The diagnostics of the returned point back to unmeasured (NaN).
void clear_diagnostics(SqpResult &out) {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    out.convergence = SqpConvergence{};
    out.stationarity = nan;
    out.feasibility = nan;
    out.complementarity = nan;
    detail::engine_rows(out).feasibility_e = nan;
    detail::engine_rows(out).feasibility_i = nan;
}

bool rows_finite(const NlpEval &ev) {
    return ev.ce.allFinite() && ev.ci.allFinite() && jacobian_values_finite(ev);
}

bool objective_finite(const NlpEval &ev) { return std::isfinite(ev.f) && ev.grad.allFinite(); }

// The constraints first, so that they are measured when the objective throws; if they fail the
// objective is not asked. `skip_*`: not asked again, as it has failed at this point before.
PointReading read_rows_then_objective(AssemblyEvalSeam &seam, const Vec &x, bool skip_f,
                                      bool skip_gradient) {
    PointReading r;
    const auto note = [&r](std::string words, bool thrown) {
        if (r.failure.empty()) {
            r.failure = std::move(words);
            r.thrown = thrown;
        }
    };
    try {
        r.ev = seam.eval_constraints(x);
    } catch (const EvaluationError &e) {
        r.ev = unevaluable_bundle(seam);
        note(e.what(), true);
        return r;
    }
    if (!rows_finite(r.ev)) {
        note(r.ev.ce.allFinite() && r.ev.ci.allFinite() ? "constraint Jacobian entry"
                                                        : "constraint value",
             false);
        return r;
    }
    if (!skip_f) {
        try {
            seam.add_objective_value(r.ev, x);
            if (!std::isfinite(r.ev.f)) {
                r.ev.f = std::numeric_limits<double>::quiet_NaN();
                note("objective value", false);
            }
        } catch (const EvaluationError &e) {
            note(e.what(), true);
        }
    }
    if (!skip_gradient) {
        try {
            seam.add_objective_gradient(r.ev, x);
            if (!r.ev.grad.allFinite()) {
                note("objective gradient", false);
            }
        } catch (const EvaluationError &e) {
            note(e.what(), true);
        }
    }
    r.ev.all_finite = objective_finite(r.ev);
    return r;
}

// Multiplier times distance for the bounds, where grad L and with it the multipliers are unknown.
// NaN if a variable lies inside one of its bounds by no more than `bound_tol`, otherwise 0.
static double bound_complementarity_without_prices(const AssemblyEvalSeam &seam, const Vec &x,
                                                   double bound_tol) {
    for (Index i = 0; i < x.size(); ++i) {
        const double above_lower = x(i) - seam.lower()(i);
        const double below_upper = seam.upper()(i) - x(i);
        if ((above_lower > 0.0 && above_lower <= bound_tol) ||
            (below_upper > 0.0 && below_upper <= bound_tol)) {
            return std::numeric_limits<double>::quiet_NaN();
        }
    }
    return 0.0;
}

// Measures a point whose objective may be missing. `finite` then speaks of x, the rows, their
// Jacobians, the multipliers and the sum grad f + J^T lambda, with 0 for a missing gradient.
// Without the gradient stationarity is NaN, and complementarity too where a bound's multiplier
// matters.
SqpKkt evaluate_kkt_without_objective(const AssemblyEvalSeam &seam, const NlpEval &ev, const Vec &x,
                                      const Vec &lambda_e, const Vec &lambda_i, double bound_tol) {
    if (ev.all_finite && jacobian_values_finite(ev)) {
        return evaluate_kkt(seam, ev, x, lambda_e, lambda_i, bound_tol);
    }
    const bool gradient_measured = ev.grad.allFinite();
    NlpEval parts = ev;
    parts.f = 0.0;
    if (!gradient_measured) {
        parts.grad.setZero();
    }
    parts.all_finite = rows_finite(ev);
    SqpKkt kkt = evaluate_kkt(seam, parts, x, lambda_e, lambda_i, bound_tol);
    if (!gradient_measured && kkt.finite) { // every residual is NaN where it is not
        kkt.stationarity = std::numeric_limits<double>::quiet_NaN();
        // Nor has a bound a multiplier: J^T lambda alone is none.
        kkt.bound_products.setConstant(std::numeric_limits<double>::quiet_NaN());
        kkt.bound_complementarity = bound_complementarity_without_prices(seam, x, bound_tol);
        kkt.complementarity = std::isnan(kkt.bound_complementarity) ? kkt.bound_complementarity
                                                                    : kkt.row_complementarity;
    }
    return kkt;
}

FinalMeasurement final_measurement(AssemblyEvalSeam &seam, bool rests_on_rows, const Vec &x,
                                   const Vec &lambda_e, const Vec &lambda_i, double bound_tol,
                                   bool skip_f, bool skip_gradient, EvaluationErrors &log) {
    static constexpr const char *kWhere = "in the final measurement of the returned point";
    FinalMeasurement m;
    if (rests_on_rows) {
        PointReading reading = read_rows_then_objective(seam, x, skip_f, skip_gradient);
        m.ev = std::move(reading.ev);
        if (!reading.failure.empty()) {
            m.failure = reading.thrown
                            ? fmt::format("EvaluationError {}: {}", kWhere, reading.failure)
                            : fmt::format("non-finite {} {}", reading.failure, kWhere);
        }
    } else {
        try {
            m.ev = seam.eval_full(x, lambda_e, lambda_i);
            if (!m.ev.all_finite || !jacobian_values_finite(m.ev)) {
                m.failure = fmt::format("non-finite {} {}", nonfinite_value_name(m.ev), kWhere);
            }
        } catch (const EvaluationError &e) {
            m.ev = unevaluable_bundle(seam);
            m.failure = fmt::format("EvaluationError {}: {}", kWhere, e.what());
        }
    }
    m.kkt = evaluate_kkt_without_objective(seam, m.ev, x, lambda_e, lambda_i, bound_tol);
    m.gradient_measured = m.ev.grad.allFinite();
    if (!std::isfinite(m.ev.f)) {
        m.ev.f = std::numeric_limits<double>::quiet_NaN();
    }
    if (m.failure.empty() && !m.kkt.finite) {
        // The values are finite, but a multiplier or the sum grad L is not.
        m.failure = fmt::format("non-finite {} {}", nonfinite_value_name(m.ev), kWhere);
    }
    if (!m.failure.empty()) {
        note_evaluation_error(log, m.failure);
    }
    m.verdict_measured = m.kkt.finite && (rests_on_rows || objective_finite(m.ev));
    return m;
}

// Needs a measurement whose constraints were read. What was not measured makes the results NaN that
// read it.
detail::DeclaredDiagnostics declared_diagnostics_of(const FinalMeasurement &m,
                                                    const AssemblyEvalSeam &seam, const Vec &x,
                                                    const Vec &lambda_e, const Vec &lambda_i,
                                                    const Vec &z, double bound_tol) {
    detail::DeclaredDiagnostics d = detail::compute_declared_diagnostics(
        x, lambda_e, lambda_i, detail::warm_start_prices(z),
        m.gradient_measured ? m.ev.grad : Vec(Vec::Zero(x.size())), m.ev.Je, m.ev.Ji, m.ev.ce,
        m.ev.ci, seam.lower(), seam.upper(), {}, bound_tol);
    const bool prices_measured = z.allFinite();
    if (!m.gradient_measured || !prices_measured) {
        d.stationarity = std::numeric_limits<double>::quiet_NaN();
    }
    if (!prices_measured) {
        d.complementarity = std::numeric_limits<double>::quiet_NaN();
    }
    return d;
}

// For a returned point whose final measurement is incomplete: feasibility and, with the multipliers
// that are returned, complementarity. That can differ from the value of the convergence test, which
// takes a bound's multiplier from grad L. The rest is NaN, and all of it if the rows were not read.
void report_measured_parts(SqpResult &out, const AssemblyEvalSeam &seam, const Vec &ce,
                           const Vec &ci, double bound_tol) {
    clear_diagnostics(out);
    auto &rows = detail::engine_rows(out);
    if (ce.size() != seam.me() || ci.size() != seam.mi() || rows.lambda_i.size() != seam.mi() ||
        out.x.size() != seam.n() || out.z.size() != seam.n() || !ce.allFinite() ||
        !ci.allFinite()) {
        rows.ce.resize(0);
        rows.ci.resize(0);
        return;
    }
    // A multiplier that was not measured counts as 0; as NaN it would spoil the feasibility too.
    const detail::DeclaredDiagnostics d = detail::compute_declared_diagnostics_from_grad_lag(
        out.x, rows.lambda_i, detail::warm_start_prices(out.z), Vec::Zero(seam.n()), ce, ci,
        seam.lower(), seam.upper(), {}, bound_tol);
    rows.feasibility_e = d.feasibility_e;
    rows.feasibility_i = d.feasibility_i;
    rows.ce = ce;
    rows.ci = ci;
    out.feasibility = detail::combine_feasibility(d.feasibility_e, d.feasibility_i);
    out.convergence.feasibility = out.feasibility;
    double products = 0.0;
    for (Index j = 0; j < ci.size(); ++j) {
        products = std::max(products, std::abs(rows.lambda_i(j)) * std::max(0.0, -ci(j)));
    }
    const double bound_products = bound_complementarity_without_prices(seam, out.x, bound_tol);
    out.convergence.complementarity = std::isnan(bound_products) ? bound_products : products;
    if (out.z.allFinite()) {
        out.complementarity = d.complementarity;
    }
}

// A failure is not counted here. `failure` gets the words of the model, for the step back or the
// end that follows, or for note_derivative_failure.
void refresh_derivatives_at(AssemblyEvalSeam &seam, NlpEval &ev, const Vec &x,
                            std::string &failure) {
    try {
        seam.refresh_derivatives(ev, x);
    } catch (const EvaluationError &e) {
        failure = std::string("EvaluationError in the derivatives: ") + e.what();
        ev.grad = Vec::Constant(seam.n(), std::numeric_limits<double>::quiet_NaN());
        ev.all_finite = false;
    }
}

// Counts a failure of refresh_derivatives_at, or a value it left that is not finite.
void note_derivative_failure(EvaluationErrors &log, const NlpEval &ev, const std::string &failure,
                             const char *where) {
    if (!failure.empty()) {
        note_evaluation_error(log, fmt::format("{} {}", failure, where));
    } else {
        note_nonfinite_values(log, ev, where);
    }
}

// Which block of a subproblem is not finite, for a message.
const char *nonfinite_subproblem_name(const QpProblem &qp) {
    if (!stored_values_finite(qp.H)) {
        return "Lagrangian Hessian entry";
    }
    if (!stored_values_finite(qp.Ae) || !stored_values_finite(qp.Ai)) {
        return "constraint Jacobian entry";
    }
    if (!qp.g.allFinite()) {
        return "objective gradient";
    }
    return "constraint value";
}

// The subproblem without its box. A Hessian can be infinite where f and c are finite (|t|^p with 1
// < p < 2 at t = 0), which a test of the values does not find.
bool subproblem_data_finite(const QpProblem &qp) {
    return qp.g.allFinite() && qp.be.allFinite() && qp.bi.allFinite() &&
           stored_values_finite(qp.H) && stored_values_finite(qp.Ae) && stored_values_finite(qp.Ai);
}

// The box as the QP engines take it (QpProblem::validate_values): no NaN, no lower bound +inf, no
// upper bound -inf. Crossed finite bounds are legal here.
bool subproblem_box_legal(const QpProblem &qp) {
    constexpr double kInf = std::numeric_limits<double>::infinity();
    for (Index i = 0; i < qp.lower.size(); ++i) {
        const double lo = qp.lower(i);
        const double up = qp.upper(i);
        if (std::isnan(lo) || std::isnan(up) || lo == kInf || up == -kInf) {
            return false;
        }
    }
    return true;
}

// Tests what the engine is given. With a quasi-Newton model (`qn`) that is more than the
// subproblem: for the kernel engine (`kernel_solves`) the model's own matrices, for the others the
// lifted problem, which the solve that follows uses again. A failure of the lift that `inner_call`
// catches means: not admissible.
bool subproblem_admissible(const QpProblem &qp, detail::QnLiftBridge *qn,
                           detail::InnerPlace lift_place, detail::InnerFailures *failures,
                           bool kernel_solves) {
    if (!subproblem_data_finite(qp) || !subproblem_box_legal(qp)) {
        return false;
    }
    if (qn == nullptr) {
        return true;
    }
    if (kernel_solves) {
        bool finite = false;
        if (detail::inner_call(lift_place, failures, nullptr,
                               [&] { finite = qn->hessian_data_finite(); })) {
            return false;
        }
        return finite;
    }
    const QpProblem *const lifted = detail::inner_lift_of(lift_place, failures, *qn, qp);
    return lifted != nullptr && subproblem_data_finite(*lifted) && subproblem_box_legal(*lifted);
}

// The answer for a problem that the screen refused and no engine saw: kNumericalError without a
// point, as from an engine that failed.
QpSolution screened_subproblem_failure(const QpProblem &qp) {
    QpSolution qs;
    detail::refuse_broken_qp_answer(qs, qp.n(), qp.me(), qp.mi());
    return qs;
}

} // namespace hven::detail
