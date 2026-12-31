// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// sqp_evaluation.cpp -- measures a point: model values, KKT residuals, prices.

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

#include "sqp_solver_internal.h"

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

// THE COLUMN FACTORS A CALLER-UNIT READING USES: the installed ones, or unit factors (held in
// @p storage) when only the row/objective layer is scaled.
const Vec &column_factors_or_ones(const Vec *installed, Index n, Vec &storage) {
    if (installed != nullptr) {
        return *installed;
    }
    storage = Vec::Ones(n);
    return storage;
}

// A face refinement's outcome as it enters the driver: THE ANSWER GUARD AT THE SOURCE
// (qp_inexact_acceptance.h), after the seam's injector.
QpStatus admitted_face(const QpProblem &qp, QpStatus outcome, QpSolution &out) {
    if (outcome == QpStatus::kOptimal || outcome == QpStatus::kInexact) { // out.status == outcome
        HVEN_SQP_SEAM_SOURCE(out);
    }
    return admit_face_answer(qp, outcome, out);
}

// A shared_ptr that OWNS NOTHING, aimed at a model the CALLER owns.
//
// shared_ptr's aliasing constructor over an EMPTY owner: the stored pointer is
// `&model`, there is no control block, and destruction does nothing at all.
// That is exactly the shape a bridge built for the duration of one solve()
// call needs. This class's model-taking overloads have always taken a
// `const NlpModel &` whose lifetime is the caller's business and which
// outlives the call by their own precondition; wrapping it in an OWNING handle
// would be a claim on that lifetime none of them is entitled to make, and
// copying the model is not on the table (NlpModel is an interface).
//
// The bridge's own null check reads the STORED pointer, not the owner, so a
// borrowed handle is a legal argument -- and `&model` is never null.
std::shared_ptr<const NlpModel> borrow_model(const NlpModel &model) {
    return std::shared_ptr<const NlpModel>(std::shared_ptr<const void>(), &model);
}

// One block of a laid bridge's structure as a matrix over the block's own rows: the pattern the
// model's evaluations return. The values mean nothing.
SpMatRM laid_pattern(const NlpModelAssembly &bridge, ClaimBlock block, Index row_offset,
                     Index rows) {
    std::vector<Eigen::Triplet<double>> t;
    t.reserve(static_cast<std::size_t>(block.count));
    for (int k = block.start; k < block.start + block.count; ++k) {
        t.emplace_back(bridge.kkt_claim_rows()(k) - row_offset, bridge.kkt_claim_cols()(k), 1.0);
    }
    SpMatRM m(rows, bridge.model().n());
    m.setFromTriplets(t.begin(), t.end());
    m.makeCompressed();
    return m;
}

// THE BOX IS THE MODEL'S OTHER SIZED RETURN, and it is checked ONCE, here,
// rather than at each of the several sites that index it. lower()/upper() are
// read coordinate-wise by evaluate_kkt's activity test and by the subproblem's
// l - x .. u - x window, both of which loop i = 0..n-1 with no size of their
// own to compare against; a model returning a short box therefore reads out of
// bounds in Release, where Eigen's own assert is compiled out. Two O(1)
// comparisons per solve, against the model's own n().
//
// AT THE MODEL BOUNDARY: the loop itself measures against the SEAM, whose box
// is materialized from the bridge's declaration and is n-sized by
// construction, so there is no model return left there to disagree with
// anything. What is being validated is what the MODEL returned, so it is
// validated where a model is handed in -- and BEFORE the bridge is built, so
// that this diagnostic (which names both blocks, both sizes and the driver
// entry the caller actually called) is the one that fires rather than the
// bridge's own single-block message.
void require_declared_box(const NlpModel &model) {
    const Index n = model.n();
    if (model.lower().size() != n || model.upper().size() != n) {
        throw std::invalid_argument(
            fmt::format("SqpSolver::solve: model.lower()/model.upper() are sized ({}, {}), "
                        "expected ({}, {}) (= model.n())",
                        model.lower().size(), model.upper().size(), n, n));
    }
}

// A VARIABLE FIXED AT AN INFINITY (lower == upper == +inf, or both -inf) describes no point. The
// model layer lets the pair through on purpose (it is neither inverted nor empty; see
// AssemblyDeclaration::validate), and the interior-point path refuses it when it configures its
// variable treatment. The SQP path refuses it at solve entry on the same terms: shifted by the
// iterate it would become a QP bound no QP engine accepts. The first such variable, or -1.
Index variable_fixed_at_infinity(const Vec &lower, const Vec &upper) {
    const Index n = std::min(lower.size(), upper.size());
    for (Index i = 0; i < n; ++i) {
        if (lower(i) == upper(i) && !std::isfinite(lower(i))) {
            return i;
        }
    }
    return -1;
}

// THE TERMINAL KKT MEASUREMENT, copied onto the solution from the SqpKkt
// measured at the point being returned. One body rather than two copies
// because there are two assembly sites -- finish() and the non-finite-iterate
// exit, which does not route through it -- and a field added to one and missed
// on the other would report a default as a measurement. Deliberately does NOT
// take kkt.z: the restoration exits replace that vector, and out.z is written
// by the caller for exactly that reason.
void record_terminal_kkt(SqpResult &out, const SqpKkt &kkt) {
    out.convergence.stationarity = kkt.stationarity;
    out.convergence.feasibility = kkt.feasibility;
    out.convergence.complementarity = kkt.complementarity;
    // residual() is std::max(stationarity, feasibility). With this order the usual implementation
    // returns a NaN stationarity, with the other it would drop it, and the standard promises
    // neither: the guard stays.
    out.convergence.kkt_residual =
        std::isnan(kkt.stationarity) ? std::numeric_limits<double>::quiet_NaN() : kkt.residual();
}

// THE SCALED-SPACE STATE A SCALED SOLVE MAY NOT EXPORT, dropped to the
// sentinels sqp_warm_state.h already defines for "not carried".
//
// The export side of the refusal `solve_impl`'s `warm_state_ingest` makes, and
// for the same reason: a funnel width bounds max_j |s_j c_j|, which no scalar
// recovers from max_j |c_j|; the two regularization parameters are set in the
// scaled subproblem's units; a hot factorization is a factorization of a
// DIFFERENT KKT matrix; and the prox block lives in the scaled dual space. A
// consumer already handles their absence, so this degrades a hop rather than
// breaking one.
//
// ONE BODY, TWO CALL SITES -- `finish` and the non-finite-iterate exit, which
// builds its own object rather than routing through it. Written once so the two
// cannot drift: a field dropped at one and exported at the other would hand a
// consumer scaled-space state labelled as caller-scale.
//
// `tr_radius` SURVIVES, and is deliberately not touched here: it is an
// l-infinity radius in the variable space, and this layer scales no variable.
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

// THE COLUMN LAYER widens it to the variable space: under column
// scaling the box IS scaled (l~ = l / d), so a box violation in the caller's units
// is the engine's times d_j; `column_units` is d, or null when no variable is
// scaled. An INACTIVE row scaling divides by nothing, so the function also serves a
// solve that scales columns alone.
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
        // NOT std::max(0.0, r) for the sum -- see constraint_violation_l1 on why
        // the NaN must survive rather than be quietly dropped.
        m.violation_l1 += (r > 0.0 || std::isnan(r)) ? r : 0.0;
    }
    // THE BOX IS IN THE VARIABLE SPACE, which the row layer does not scale, so
    // these two terms are the same in both spaces unless the column layer ran.
    for (Index i = 0; i < x.size(); ++i) {
        const double unit = column_units != nullptr ? (*column_units)(i) : 1.0;
        m.feasibility = std::max(m.feasibility, unit * std::max(0.0, lo(i) - x(i)));
        m.feasibility = std::max(m.feasibility, unit * std::max(0.0, x(i) - up(i)));
    }
    return m;
}

// I19-1, REPORT-ONLY (no decision reads these): the l1 violation of constraint values in the
// caller's row units, spelled exactly as detail::constraint_violation_l1 (so an unscaled solve's
// value is bit-equal to the engine's own h), and the same measure over the QP's linearized rows at
// the step p. `sc.active` divides by the row factor, as caller_scale_row_measures does.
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

// h at the linearization: sum |Ae p - be| + sum max(0, Ai p - bi) over the QP's own rows. Null
// when the step is not finite or the QP's rows are not row-for-row the model's (an equality-basis
// reduction changes the row set), so it never reports a number of a different problem.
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

// THE BOUND PRICES AT MOVED ROW PRICES, from grad L there: at every variable that had a price or
// counts as at a bound within `activity_tol` (evaluate_kkt's activity rule). One definition for
// what `finish` returns (through the stash) and for best_iterate's copy of the same point.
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

// THE SHARED DECLARED DIAGNOSTICS OF ONE POINT. Declared in
// sqp/sqp_solver.h, defined here with its free-function neighbours.
DeclaredDiagnosticsStash stash_declared_diagnostics(const NlpEval &ev, const SqpKkt &kkt,
                                                    const Vec &x, const Vec &lambda_i,
                                                    const Vec &lo, const Vec &up,
                                                    bool duals_describe_the_measurement,
                                                    std::optional<double> bound_activity_tol) {
    DeclaredDiagnosticsStash out;
    if (!kkt.finite) {
        // Nothing was measured at this point, and a zero would read as a
        // converged residual. The stash says so and carries nothing.
        return out;
    }
    // FROM grad_lag, not from (grad, Je, Ji): the measurement in hand already
    // folded them, and folding them a second time is arithmetic with a chance
    // of disagreeing. No exclusions -- this engine eliminates no coordinate.
    out.d = detail::compute_declared_diagnostics_from_grad_lag(
        x, lambda_i, kkt.z, kkt.grad_lag, ev.ce, ev.ci, lo, up, {}, bound_activity_tol);
    out.ce = ev.ce;
    out.ci = ev.ci;
    out.measured = true;
    // A restored point whose objective gradient is missing: kkt.grad_lag was taken without it.
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const bool gradient_measured = ev.grad.allFinite();
    if (!gradient_measured) {
        out.d.stationarity = nan;
    }
    if (duals_describe_the_measurement) {
        // THE PRICES THIS MEASUREMENT WAS TAKEN AT, recorded so that `finish`
        // can check them against the ones it EXPORTS. Two
        // things move a price between here and there: the scaling layer's
        // engine->caller map and the sign sweep.
        out.duals_measured = true;
        out.lambda_i_at = lambda_i;
        out.z_at = kkt.z;
        // THE SWEPT PRICES (the struct's note): the vector sweep_negative_face_prices
        // will export, and the dual half at it. Only the inequality block moves, so
        // grad L moves by Ji^T (swept - lambda_i) and nothing else is re-read.
        Vec swept = lambda_i;
        SsnCounters discarded;
        sweep_negative_face_prices(swept, discarded);
        if (discarded.ssn_sign_swept > 0 && ev.Ji.rows() == swept.size() &&
            ev.Ji.cols() == kkt.grad_lag.size()) {
            const Vec grad_lag_swept = kkt.grad_lag + ev.Ji.transpose() * (swept - lambda_i);
            const detail::DeclaredDiagnostics ds =
                detail::compute_declared_diagnostics_from_grad_lag(
                    x, swept, kkt.z, grad_lag_swept, ev.ce, ev.ci, lo, up, {}, bound_activity_tol);
            // THE BOUND PRICES AT THE SWEPT PRICES: grad L there, at every variable that counts
            // as at a bound. Not formed without the objective's gradient.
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
        // The caller has already replaced the multipliers `kkt.grad_lag` was
        // measured at. The PRIMAL half above still describes this point -- ce,
        // ci, the box and x are what they were -- and is kept; the two
        // quantities that read a price are unmeasured and say so.
        out.d.stationarity = std::numeric_limits<double>::quiet_NaN();
        out.d.complementarity = std::numeric_limits<double>::quiet_NaN();
    }
    return out;
}

// --- THE DRIVER'S FREE FUNCTIONS ------------------------------------------
// The evaluation, measurement, subproblem-construction and counter-folding
// helpers declared in sqp/sqp_solver.h, defined here for the same reason
// the class's own members are: none of them depends on inlining through a
// template parameter, and every one of them is driver-tier orchestration or
// instrumentation, which CLAUDE.md §5 places in a .cpp TU. They land in THIS
// TU rather than one of their own so that every in-library caller of any of
// them -- solve_impl and its neighbours in this TU, including ssn_options'
// call to ssn_fb_tol_for and the sibling free functions that reach eval_nlp,
// build_subproblem and detail::evaluate_kkt_over -- still sees across the call
// exactly as it did when they were header siblings. Their DECLARATIONS, and every word of
// their documentation, stay in the header.
//
// Definition order below follows the header's declaration order.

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
    // Same return-shape checking as eval_nlp above: eval_values writes cE/cI
    // through out-parameters, so a model that sizes either one wrong hands
    // the same out-of-range read to every consumer of this bundle. Checked
    // unconditionally, because eval_values is a SINGLE call that must produce
    // both (a 0-row block must come back size 0, just as strictly as a
    // nonzero one must come back full).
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
        // NOT std::max(0.0, v): std::max returns its FIRST argument when the
        // comparison is false, so max(0.0, NaN) is 0.0 and a NaN inequality row
        // would be silently dropped -- the exact swallowing this function is
        // documented not to do. Spelled out so the NaN survives to judge().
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
        // Spelled out, not std::max(0.0, .), so a NaN coordinate survives (see
        // constraint_violation_l1).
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

// The one body of both evaluate_kkt_over overloads; `tol_of(i)` is variable i's activity
// tolerance. The scalar overload's lambda returns its argument, so its arithmetic is the
// scalar-tolerance function's exactly.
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

    // The multipliers are folded in directly: a non-finite price on a row that is feasible or
    // has a zero Jacobian row would otherwise vanish in std::max or inf * 0 and read as converged.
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
        // With both sides active a variable has no direction to test, even in a
        // crossed box supplied by a caller measuring a point outside the solver.
        const double s = bound_stationarity(g, at_lower, at_upper);
        if (at_lower || at_upper) {
            out.z(i) = g;
        }
        out.stationarity = std::max(out.stationarity, s);
        // THE BOUNDS' COMPLEMENTARITY: the activity test above reads a price for its sign only,
        // so price times distance is charged here, at both sides of a variable active on both.
        out.bound_products(i) = bound_price_product(g, x(i), lo(i), up(i), at_lower, at_upper);
        out.bound_complementarity = std::max(out.bound_complementarity, out.bound_products(i));
    }

    if (me > 0) {
        out.feasibility = std::max(out.feasibility, ev.ce.lpNorm<Eigen::Infinity>());
    }
    for (Index j = 0; j < mi; ++j) {
        out.feasibility = std::max(out.feasibility, std::max(0.0, ev.ci(j)));
        // THE COMPLEMENTARITY MEASURE IS ONE-SIDED (v0.2.2): a price is charged against its row's
        // slack on the FEASIBLE side only, |lambda_j| * max(0, -cI_j(x)), zero at or beyond the
        // row's bound. A violation is charged once, to feasibility (the line above), never again
        // multiplied by the price: the standard slack-product measure (SNOPT's c_i pi_i with
        // c_i >= -tol; Knitro's min(lambda g, lambda, g); the interior-point engines' s * lambda).
        // A two-sided (range) row is two of these rows, each measured against its own bound; an
        // equality row has no complementarity condition. A bound's price is the model-implied z:
        // its sign is the stationarity measure's, its product with the distance is taken above.
        const double feasible_slack = ev.ci(j) < 0.0 ? -ev.ci(j) : 0.0;
        out.row_complementarity =
            std::max(out.row_complementarity, std::abs(lambda_i(j)) * feasible_slack);
        // THE DUAL-SIGN READING: a wrong-signed inequality price in
        // the stationarity measure's own units -- the most it can move grad L, |lambda_j^-| x
        // ||grad cI_j||inf, never read below the price itself.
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

CallerStationarityVerdict caller_stationarity_guard(const SqpKkt &kkt, const NlpEval &ev,
                                                    const Vec &lambda_e, const Vec &lambda_i,
                                                    const Vec &x, const Vec &lo, const Vec &up,
                                                    double bound_tol, const Vec &per_var_tol,
                                                    double obj, const Vec &d, double tol) {
    CallerStationarityVerdict out;
    const Index n = x.size();
    // THE INPUT CONTRACT: every block correctly sized and finite where it must be, or the
    // guard fails closed (never accepts a point it could not read). The tolerances are
    // finite and positive (a NaN or infinite one would accept anything), the column
    // factors finite and positive, the prices finite whether or not a row stores an
    // entry (a NaN price on a structurally empty row would otherwise escape the sum), and
    // the box NaN-free (an infinite bound is an absent one).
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
        // The activity tolerance is the caller's, in the caller's units: x - l = d_j (x~ - l~).
        const double act =
            engine_activity_tolerance(per_var_tol.size() == n ? per_var_tol(j) : bound_tol, d(j));
        const bool at_lower = (x(j) - lo(j)) <= act;
        const bool at_upper = (up(j) - x(j)) <= act;
        const double s = bound_stationarity(kkt.grad_lag(j), at_lower, at_upper);
        // obj * d_j maps a caller-unit residual to this component.
        const double unit = obj * d(j);
        // Nor is a component read against an allowance that is not finite.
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
polish_stationarity_multipliers(const SqpKkt &kkt, const NlpEval &ev, const Vec &lambda_e,
                                const Vec &lambda_i, const Vec &x, const Vec &lo, const Vec &up,
                                double bound_tol, const Vec &per_var_tol, double obj, const Vec &d,
                                int threads, hven::linear::DensePolicy dense, Index *factorizations,
                                bool sign_screen) {
    const Index n = x.size();
    const Index me = lambda_e.size();
    const Index mi = lambda_i.size();
    // The guard's input contract; a polish of a point the guard cannot read proposes nothing.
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
    // THE FREE COMPONENTS and their weights. A bound-active component's residual is the bound
    // price's (sided arms); the polish leaves it to the re-measurement.
    std::vector<Index> free_pos(static_cast<std::size_t>(n), -1);
    std::vector<double> weight;
    std::vector<Index> free_cols;
    for (Index j = 0; j < n; ++j) {
        const double act =
            engine_activity_tolerance(per_var_tol.size() == n ? per_var_tol(j) : bound_tol, d(j));
        if ((x(j) - lo(j)) <= act || (up(j) - x(j)) <= act) {
            continue;
        }
        // 1 / min(1, obj d_j): the tighter of the engine test and the guard.
        const double scale = std::min(1.0, obj * d(j));
        if (!(scale > 0.0) || !std::isfinite(scale)) {
            return std::nullopt;
        }
        free_pos[static_cast<std::size_t>(j)] = static_cast<Index>(free_cols.size());
        free_cols.push_back(j);
        weight.push_back(1.0 / scale);
    }
    // THE ROWS TO MOVE: every equality row, every inequality row with a positive price.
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
    // M = W J~_U' on the free components, each column (row of U) normalized to unit 2-norm.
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
    // The factorization and every refinement solve sit inside ONE guard: a failed
    // analysis or solve is a BackendError on either arm, a failed factorization usually a status.
    // Whatever the backend does, the polish only PROPOSES; a failure of any kind
    // is no proposal and the refusal stands -- never an exception out of the solve.
    try {
        factor.analyze(K);
        if (factorizations != nullptr) {
            ++*factorizations; // the attempt is charged whether or not the backend accepts it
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
    // A sign-infeasible inequality price is no candidate: the export would sweep it.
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

InfeasibleExitFault infeasible_exit_fault(NlpEval rows, const Vec &x, const Vec &lo, const Vec &up,
                                          const Vec &lambda_e, const Vec &lambda_i, const Vec &z,
                                          double feasibility_tol, double optimality_tol,
                                          const Vec *column_factors, const Vec *column_units) {
    const Index n = x.size();
    const Index me = rows.ce.size();
    const Index mi = rows.ci.size();
    if (lo.size() != n || up.size() != n || z.size() != n || lambda_e.size() != me ||
        lambda_i.size() != mi || rows.Je.rows() != me || rows.Ji.rows() != mi ||
        (me > 0 && rows.Je.cols() != n) || (mi > 0 && rows.Ji.cols() != n) || !z.allFinite() ||
        !rows.ce.allFinite() || !rows.ci.allFinite()) {
        return InfeasibleExitFault::kNotMeasured;
    }
    // The violation has no objective term.
    rows.f = 0.0;
    rows.grad = Vec::Zero(n);
    rows.all_finite = true;
    SqpKkt slope = evaluate_kkt_over(n, me, mi, lo, up, rows, x, lambda_e, lambda_i,
                                     Vec(Vec::Constant(n, feasibility_tol)));
    if (!slope.finite) {
        return InfeasibleExitFault::kNotMeasured;
    }
    const double counts_as_zero = kCertificateViolationMargin * feasibility_tol;
    bool violated = false;
    for (Index i = 0; i < me; ++i) {
        const double c = rows.ce(i);
        const double price = lambda_e(i);
        if (!(std::abs(price) <= 1.0 + optimality_tol)) {
            return InfeasibleExitFault::kRowMultipliers;
        }
        if (std::abs(c) > counts_as_zero) {
            violated = true;
            if (!(std::abs(price - std::copysign(1.0, c)) <= optimality_tol)) {
                return InfeasibleExitFault::kRowMultipliers;
            }
        }
    }
    for (Index j = 0; j < mi; ++j) {
        const double price = lambda_i(j);
        if (!(price >= 0.0) || !(price <= 1.0 + optimality_tol)) {
            return InfeasibleExitFault::kRowMultipliers;
        }
        if (rows.ci(j) > counts_as_zero) {
            violated = true;
            if (!(std::abs(price - 1.0) <= optimality_tol)) {
                return InfeasibleExitFault::kRowMultipliers;
            }
        }
    }
    if (!(slope.row_complementarity <= optimality_tol)) { // max_j price * slack
        return InfeasibleExitFault::kRowMultipliers;
    }
    if (!violated) {
        return InfeasibleExitFault::kNoViolation;
    }
    const auto slope_passes = [&](const SqpKkt &k, const Vec &lower, const Vec &upper) {
        return column_factors == nullptr
                   ? stationarity_within(k, optimality_tol)
                   : caller_stationarity_guard(k, rows, lambda_e, lambda_i, x, lower, upper,
                                               feasibility_tol, Vec(), 1.0, *column_factors,
                                               optimality_tol)
                         .accepted;
    };
    if (!slope_passes(slope, lo, up)) {
        return InfeasibleExitFault::kSlope;
    }
    // A slope that a side absorbs is a price: times the distance from that side it is zero too,
    // over the engine's active set and, on a column-scaled solve, over the caller's.
    double bound_product = slope.bound_complementarity;
    if (column_factors != nullptr) {
        bound_product =
            std::max(bound_product, caller_stationarity_guard(slope, rows, lambda_e, lambda_i, x,
                                                              lo, up, feasibility_tol, Vec(), 1.0,
                                                              *column_factors, optimality_tol)
                                        .bound_product);
    }
    if (!(bound_product <= optimality_tol)) {
        return InfeasibleExitFault::kBoundPrices;
    }
    // What the bound prices leave of the slope, in every component: no side is open to it.
    SqpKkt left = slope;
    left.grad_lag -= z;
    left.stationarity = nan_sticky_inf_norm(left.grad_lag);
    if (!slope_passes(left, Vec::Constant(n, -std::numeric_limits<double>::infinity()),
                      Vec::Constant(n, std::numeric_limits<double>::infinity()))) {
        return InfeasibleExitFault::kBoundPrices;
    }
    if (!relative_end_test(rows.Je, rows.Ji, rows.ce, rows.ci, x, lo, up, lambda_e, lambda_i,
                           feasibility_tol, column_units)
             .passes()) {
        return InfeasibleExitFault::kSlopeOfRest;
    }
    return InfeasibleExitFault::kNone;
}

const char *infeasible_exit_fault_words(InfeasibleExitFault fault) {
    switch (fault) {
    case InfeasibleExitFault::kNone:
        return "";
    case InfeasibleExitFault::kNotMeasured:
        return "a constraint, a derivative or a multiplier is not finite there";
    case InfeasibleExitFault::kNoViolation:
        return "no constraint is violated by more than 2 * feasibility_tol in your units";
    case InfeasibleExitFault::kRowMultipliers:
        return "the multipliers found do not fit the violations of all constraints";
    case InfeasibleExitFault::kSlope:
        return "the slope of the total violation is not zero to optimality_tol";
    case InfeasibleExitFault::kSlopeOfRest:
        return "the slope of the total violation is small, but not against the violation left "
               "beyond feasibility_tol: a point that satisfies the constraints may lie farther "
               "away";
    case InfeasibleExitFault::kSlopeOfActive:
        return "with the multipliers found, the slope of the total violation is not zero to "
               "optimality_tol when only the constraints that are violated or active there to "
               "feasibility_tol are counted: these multipliers also rest on another constraint, or "
               "leave one out that is violated by one to two times feasibility_tol";
    case InfeasibleExitFault::kBoundPrices:
        return "the bound multipliers found do not fit the slope of the total violation";
    case InfeasibleExitFault::kNotChecked:
        return "the second-order check of the point was due and did not run";
    case InfeasibleExitFault::kRounding:
        return "the slope of the total violation is small, but too little violation is left beyond "
               "feasibility_tol and beyond what rounding in the values of the constraints can "
               "account for: the point may satisfy them";
    }
    return "";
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
    // THE SEED: unit prices on the near-active rows, zero elsewhere. polish moves exactly the
    // equality rows and the positively priced inequality rows, and its candidate is the least-
    // squares price vector over them (the seed sets only the weights).
    const Vec seed_e = Vec::Zero(me);
    Vec seed_i = Vec::Zero(mi);
    for (Index j = 0; j < mi; ++j) {
        if (ev.ci(j) >= -near_active_tol) {
            seed_i(j) = 1.0;
        }
    }
    for (int pass = 0; pass <= kHessianFreeMultiplierPasses; ++pass) {
        // NO ROW TO PRICE: the prices are zero, and nothing is factorized.
        if (me == 0 && !(seed_i.array() > 0.0).any()) {
            return std::make_pair(Vec(Vec::Zero(me)), Vec(Vec::Zero(mi)));
        }
        const SqpKkt k = measure(seed_e, seed_i);
        auto cand =
            polish_stationarity_multipliers(k, ev, seed_e, seed_i, x, lo, up, bound_tol,
                                            per_var_tol, obj, d, threads, dense, factorizations,
                                            /*sign_screen=*/false);
        if (!cand) {
            return std::nullopt;
        }
        bool dropped = false;
        for (Index j = 0; j < mi; ++j) {
            if (cand->second(j) < 0.0) {
                seed_i(j) = 0.0; // a negative price: the row leaves the set
                dropped = true;
            }
        }
        if (!dropped) {
            return cand;
        }
    }
    return std::nullopt;
}

// The model-taking helpers' threshold, validated at their boundary as the
// options validate common.infinite_bound.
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
        kkt_bound_tol_.size() == 0
            ? evaluate_kkt(seam, ev, x, lambda_e, lambda_i, opts_.common.feasibility_tol)
            : detail::evaluate_kkt_over(seam.n(), seam.me(), seam.mi(), seam.lower(), seam.upper(),
                                        ev, x, lambda_e, lambda_i, kkt_bound_tol_);
    // THE DUAL-SIGN CONJUNCT READS THE CALLER'S UNITS. On a
    // scaled solve the engine's J~ = R J D and lambda~ = obj lambda / r make |lambda~^-| ||J~_j||
    // differ from the caller's |lambda^-| ||J_j|| by r, obj and the column factors (column
    // scaling alone: ||J D|| for ||J||, so a price cancelling a shrunk column passes in engine
    // units and fails in the caller's). The reading is re-taken through those factors; an
    // unscaled solve's engine units are the caller's and are left alone.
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
        // Each price in the caller's units. A price that is not a number stays: no limit but tol.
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

// The rows' prices from the engine's blocks: SolveResult::lambda is filled after the last check.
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
         finish_absolute_at_cut_)) {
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
        // The window is centred on the clamped seed primal (every retry seeding zeroes it), as
        // the walk centres it; where it misses the box the box alone is used.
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
        // Comparisons, not std::clamp: an infinite bound gives an infinite room and clamps
        // nothing, and a NaN step compares false both ways and is left for the caller's guard.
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

void sweep_negative_face_prices(Vec &lambda_i, SsnCounters &counters) {
    for (Index j = 0; j < lambda_i.size(); ++j) {
        if (lambda_i(j) < 0.0) {
            counters.ssn_sign_sweep_max = std::max(counters.ssn_sign_sweep_max, -lambda_i(j));
            lambda_i(j) = 0.0;
            ++counters.ssn_sign_swept;
        }
    }
}

// Every STORED value of a sparse matrix is finite (compressed or not).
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

// NlpEval::all_finite screens f/grad/cE/cI and NOT the Jacobians (sqp_solver.h's
// NlpEval), which RestorationModel reads for its slack sigmas -- so a restoration
// start candidate's STORED Je/Ji values are screened by this instead.
bool jacobian_values_finite(const NlpEval &ev) {
    return stored_values_finite(ev.Je) && stored_values_finite(ev.Ji);
}

// --- EVALUATION FAILURE AT A TRIAL POINT ----------------------------
//
// The model's EvaluationError at a trial point is the same fact as a non-finite
// value there, and this driver already has the machinery for that one: a
// non-finite trial is rejected and the radius shrunk, an accepted point whose
// derivatives are not finite is rolled back. So each trial evaluation below
// catches EvaluationError -- and nothing else: every other exception propagates
// unchanged -- and hands back a bundle that reads as un-evaluable everywhere the
// driver screens (all_finite false, NaN values), counting the failure in
// SolveResult::evaluation_errors. A non-finite trial is counted there too.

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

// The model's own values, every one of them. NlpEval::all_finite differs both ways: it
// leaves the Jacobians out and screens J^T lambda, which can overflow over finite entries.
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

// A values-only trial evaluation (the line-search trial, the SOC point, the
// failure step, the box projection).
NlpEval trial_values(AssemblyEvalSeam &seam, const Vec &x, EvaluationErrors &log) {
    try {
        NlpEval ev = seam.eval_nlp_values(x);
        if (!ev.all_finite) [[unlikely]] {
            note_evaluation_error(log, std::string("non-finite ") + nonfinite_value_name(ev) +
                                           " at a trial point");
            // THE JUDGE MUST SEE IT. The strategy rejects a non-finite StepContext
            // up front, but it reads f and the violation h, and a -Inf in an
            // inequality row (c_I <= 0) has a violation of exactly 0: without this
            // line a trial with a finite objective and such a row is judged on f
            // alone and can be accepted. A NaN objective makes the context
            // non-finite, so every such trial takes the rejection path.
            ev.f = std::numeric_limits<double>::quiet_NaN();
            // DEFENSIVE: no derivative was read, and the zeros of a values-only bundle are no data.
            // Every reader today tests all_finite or the KKT measurement's flag first, or reads the
            // gradient anew; this guards one that would take the zeros for a stationary point.
            ev.grad.setConstant(std::numeric_limits<double>::quiet_NaN());
        }
        return ev;
    } catch (const EvaluationError &e) {
        note_evaluation_error(log, e.what());
        return unevaluable_bundle(seam);
    }
}

// A full trial evaluation (a restoration start candidate, the acceptable label's read). A
// failure is one count, thrown or not finite.
NlpEval trial_full(AssemblyEvalSeam &seam, const Vec &x, const Vec &lambda_e, const Vec &lambda_i,
                   EvaluationErrors &log, const char *where) {
    try {
        NlpEval ev = seam.eval_nlp(x, lambda_e, lambda_i);
        note_nonfinite_values(log, ev, where);
        return ev;
    } catch (const EvaluationError &e) {
        note_evaluation_error(log, e.what());
        return unevaluable_bundle(seam);
    }
}

// Every diagnostic of the returned point back to unmeasured (NaN).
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

// The constraints first: an objective that throws then leaves them measured, and constraints that
// fail end the reading. Each part is asked for once, and `skip_*` names what is not asked for: it
// has failed at this point before.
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

// THE BOUNDS' PRODUCTS WITHOUT THEIR PRICES. A bound's price is a component of grad L. Where that
// could not be formed the largest product is still 0 if no variable is beside a side it counts as
// active at (evaluate_kkt's activity rule): on the side, or beyond it, the product is 0 at any
// price. Otherwise it is not known: NaN, never the value at some other price.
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

// THE KKT MEASUREMENT OF A POINT WHOSE OBJECTIVE MAY BE MISSING. `finite` is the constraints'
// flag: it is true when x, the rows, their Jacobians and the multipliers are finite and the sum
// grad f + J^T lambda, taken with 0 for a missing gradient, does not overflow. Feasibility and the
// rows' complementarity need no objective; stationarity and the bounds' prices need its gradient.
// Without one stationarity is NaN, and so is complementarity where it depends on such a price.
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
        // AND NO BOUND HAS A PRICE: J^T lambda alone is not one.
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
            m.ev = seam.eval_nlp(x, lambda_e, lambda_i);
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
        // Every value is finite and their sum is not.
        m.failure = fmt::format("non-finite {} {}", nonfinite_value_name(m.ev), kWhere);
    }
    if (!m.failure.empty()) {
        note_evaluation_error(log, m.failure);
    }
    m.verdict_measured = m.kkt.finite && (rests_on_rows || objective_finite(m.ev));
    return m;
}

// THE SHARED DIAGNOSTICS FROM A FINAL MEASUREMENT whose constraints were read, at the returned x
// and prices. A price or a gradient that was not measured leaves NaN in what reads it, and in
// nothing else.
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

// THE DIAGNOSTICS OF A RETURNED POINT WHOSE FINAL MEASUREMENT IS INCOMPLETE, from its row values
// alone: feasibility, and complementarity beside the returned prices. The convergence test's own
// complementarity takes a bound's price from grad L, which is not formed here
// (bound_complementarity_without_prices). The rest is NaN, and so is everything where the rows were
// not read.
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
    // A price that is not measured takes no part, or it would undo the feasibility too.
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

// The derivatives of an accepted (or about-to-be-judged) point. A failure is
// not counted here: the point becomes the iterate, the iterate measurement
// finds its gradient non-finite, and the rollback (or the exit) that follows
// counts and names it -- `failure` carries the model's own words there.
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

// The count of a derivative refresh that no rollback or exit follows (refresh_derivatives_at).
void note_derivative_failure(EvaluationErrors &log, const NlpEval &ev, const std::string &failure,
                             const char *where) {
    if (!failure.empty()) {
        note_evaluation_error(log, fmt::format("{} {}", failure, where));
    } else {
        note_nonfinite_values(log, ev, where);
    }
}

// A restoration sub-solve's own reason, for the parent's message.
std::string describe_sub_solve_failure(StopReason reason, const std::string &detail) {
    if (!detail.empty()) {
        return detail;
    }
    switch (reason) {
    case StopReason::kRestorationRefused:
        return "a restoration request inside it could not be serviced";
    case StopReason::kSubproblemFailure:
        return "its QP subproblem failed";
    default:
        return to_string(reason);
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

// THE SUBPROBLEM'S DATA, screened before any kernel sees it: H, g, the
// two Jacobian blocks and both right-hand sides. The box is subproblem_box_legal's.
// A model whose Hessian is infinite at a point where f and c are finite (a |t|^p term
// with 1 < p < 2 at t = 0) passes every value-level check the driver makes and would
// otherwise reach the walk's dense factor.
bool subproblem_data_finite(const QpProblem &qp) {
    return qp.g.allFinite() && qp.be.allFinite() && qp.bi.allFinite() &&
           stored_values_finite(qp.H) && stored_values_finite(qp.Ae) && stored_values_finite(qp.Ai);
}

// THE SUBPROBLEM'S BOX, as every QP engine accepts it (QpProblem::validate_values): no NaN
// bound, no lower bound at +inf, no upper bound at -inf. Absent sides and crossed finite bounds
// are legal. The model's box carries none of the three (the model layer refuses NaN bounds and
// a pair with no interval; the SQP entry refuses a variable fixed at an infinity), and the
// driver's operations on it keep it so: the shift by the iterate cannot make a NaN and its one
// overflow (an iterate outside the box by more than the double range) is clamped where the
// subproblem is built (clamp_shifted_box); a trust region, a step limit or an elastic window
// only intersects it with finite or same-sided limits; an elastic slack's ceiling is a finite
// violation over a finite scale, or +inf, once the rung's data pass. Checked all the same, in
// one pass, on every problem the screen reads.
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

// THE SCREEN ON THE PROBLEM A KERNEL IS HANDED: its data and its box, and under the
// quasi-Newton model (qn non-null) the model's own Hessian data when the active-set kernel
// solves it (kernel_solves: it is given S and the two factors, so no lift is built), else the
// lifted problem the bridge passes on, whose added terms come from the quasi-Newton model and are
// not the subproblem's own data. The lift is the bridge's cached one, so the solve that follows
// reuses it: no second lift is built. It is built ahead of the engine's call, so an exception out
// of it is answered here (inner_boundary.h): a problem that cannot be lifted is not admissible.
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

// A DERIVED SUBPROBLEM THE SCREEN REFUSED (an elastic rung, a second-order correction): no
// kernel is called; the answer is a kernel's kNumericalError exit at the problem's sizes, with
// no iterate, so the caller takes the route such an exit takes there.
QpSolution screened_subproblem_failure(const QpProblem &qp) {
    QpSolution qs;
    detail::refuse_broken_qp_answer(qs, qp.n(), qp.me(), qp.mi());
    return qs;
}

} // namespace hven::detail
