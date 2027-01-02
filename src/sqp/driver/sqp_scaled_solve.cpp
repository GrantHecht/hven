// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// sqp_scaled_solve.cpp -- the solve in scaled variables, and its result in the caller's variables.
// It runs a whole solve (sqp_solver.cpp) on the scaled model, or on the caller's where no factors
// are installed.
// Not here: computing the factors, and the scaled model (`compute_column_scaling`,
// `ColumnScaledModel` in sqp/problem_scaling.cpp), the scaling of objective and rows
// (sqp_start.cpp).

#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <utility>

#include <Eigen/SparseCore>

#include <hven/core/errors.h>
#include <hven/detail/model/problem_access.h>
#include <hven/detail/solver/result_message.h>
#include <hven/detail/sqp/column_scaling.h>
#include <hven/detail/sqp/sqp_engine_selection.h>
#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/detail/warmstart/sqp_warm_access.h>
#include <hven/detail/warmstart/sqp_warm_state.h>

#include "sqp_evaluation.h"

namespace hven::detail {

// Whether the column factors of a warm start can be used: of this size, and each a power of two
// within the limit, as the rule makes them. If not, the rule is asked.
static bool carried_column_factors_usable(const Vec &f, Index n, double limit) {
    if (f.size() != n || n == 0) {
        return false;
    }
    for (Index j = 0; j < n; ++j) {
        int e = 0;
        if (!(f(j) > 0.0) || !std::isfinite(f(j)) || std::frexp(f(j), &e) != 0.5 ||
            !(f(j) >= 1.0 / limit && f(j) <= limit)) {
            return false;
        }
    }
    return true;
}

// The factors of a warm start in the form of the rule's answer. The record does not say which
// columns had data, so the extremes are taken over all.
static detail::ColumnScaling carried_column_scaling(const Vec &f) {
    detail::ColumnScaling cs;
    cs.col_min = f.minCoeff();
    cs.col_max = f.maxCoeff();
    cs.spread = cs.col_max / cs.col_min;
    if ((f.array() != 1.0).any()) {
        cs.active = true;
        cs.cols = f;
    }
    return cs;
}

// Whether x0 and the bounds can be divided by the factors. An overflow that only drops a bound is
// allowed; one that puts an infinity on the wrong side is not, because no point would satisfy it. A
// warm start's point is not tested here: if it overflows, the solve starts from `x0`.
static bool column_factors_representable(const NlpModelAssembly &nlp_assembly, const Vec &x0,
                                         const Vec &d) {
    const Vec &lower = nlp_assembly.model().lower();
    const Vec &upper = nlp_assembly.model().upper();
    const double threshold = nlp_assembly.infinite_bound();
    for (Index j = 0; j < d.size(); ++j) {
        const double lo = detail::normalize_bound(lower(j), threshold);
        const double up = detail::normalize_bound(upper(j), threshold);
        if ((std::isfinite(lo) && lo > 0.0 && !std::isfinite(lo / d(j))) ||
            (std::isfinite(up) && up < 0.0 && !std::isfinite(up / d(j)))) {
            return false;
        }
    }
    return detail::image_is_finite(x0, &d, detail::ColumnMap::kOver);
}

// Chooses the column factors, runs solve_impl in the scaled variables and lets finish_columns map
// the answer back. All of the solve is inside, a restoration phase too, so that every part works on
// the same problem.

SqpResult SqpSolverImpl::solve_column_scaled(AssemblyEvalSeam &seam, NlpModelAssembly &nlp_assembly,
                                             const Vec &x0, const detail::SqpWarmState &warm,
                                             SolveBudget budget) {
    validate(budget);
    if (opts_.column_scaling == SqpColumnScaling::kOff) {
        return solve_impl(seam, nlp_assembly, x0, warm, budget);
    }
    const Index n = seam.n();
    // solve_impl refuses these arguments. They go to it as they are, before the model is evaluated
    // for the rule.
    if (&seam.aggregate() != &nlp_assembly || x0.size() != n || !x0.allFinite() ||
        variable_fixed_at_infinity(seam.lower(), seam.upper()) >= 0) {
        return solve_impl(seam, nlp_assembly, x0, warm, budget);
    }
    // The rule reads the Jacobians at the point of the warm start if that can be used, else at x0;
    // moved into the bounds if the solve moves it. A solve that gives the warm start up later, and
    // starts from x0, keeps the factors.
    const bool warm_point = warm_ingest_allowed(warm, seam);
    // Factors that came with the warm start are used as they are, so that a chain of solves keeps
    // the variables of its first one.
    detail::ColumnScaling cs;
    Index probe_evals = 0;
    // Only if they were chosen under the same settings. And only if the start stays finite when it
    // is scaled.
    detail::ColumnDecisionPolicy policy;
    policy.mode = static_cast<int>(opts_.column_scaling);
    policy.threshold =
        opts_.column_scaling == SqpColumnScaling::kAuto ? opts_.column_scaling_threshold : 1.0;
    policy.factor_limit = column_factor_limit();
    policy.no_data_floor = detail::kColumnNoDataFloor;
    bool use_carried = warm_point && warm.column_policy == policy &&
                       carried_column_factors_usable(warm.column_factors, n, column_factor_limit());
    if (use_carried) {
        const Vec &f = warm.column_factors;
        use_carried =
            detail::image_is_finite(x0, &f, detail::ColumnMap::kOver) &&
            detail::image_is_finite(warm.x, &f, detail::ColumnMap::kOver) &&
            (warm.z.size() != n || detail::image_is_finite(warm.z, &f, detail::ColumnMap::kTimes));
    }
    if (use_carried) {
        cs = carried_column_scaling(warm.column_factors);
    } else {
        Vec x_rule = warm_point ? warm.x : x0;
        if (opts_.project_start_point) {
            x_rule = x_rule.cwiseMax(seam.lower()).cwiseMin(seam.upper());
        }
        // The Jacobians alone. Counted as one evaluation of values, which solve_impl adds
        // (column_probe_evals_).
        NlpEval at;
        at.grad = Vec::Zero(n);
        at.ce = Vec::Zero(seam.me());
        at.ci = Vec::Zero(seam.mi());
        at.Je = SpMatRM(seam.me(), n);
        at.Ji = SpMatRM(seam.mi(), n);
        seam.jacobians_only(at, x_rule);
        detail::ColumnScalingRule rule;
        rule.factor_limit = column_factor_limit();
        rule.threshold =
            opts_.column_scaling == SqpColumnScaling::kAuto ? opts_.column_scaling_threshold : 1.0;
        cs = detail::compute_column_scaling(n, at.Je, at.Ji, rule);
        probe_evals = 1;
        // Before factors are used, the rule is asked again with the larger entries of two points: a
        // column is small, too, where its variable is near a zero of its derivatives. If the rule
        // then asks for no factors, none are used. If it does, those of the first point stay.
        if (cs.active) {
            // Without a second point, or if its Jacobians cannot be evaluated or are not finite, no
            // factors are used. Only an EvaluationError is caught. A failed evaluation counts too.
            const std::optional<Vec> probe =
                detail::column_probe_point(x_rule, seam.lower(), seam.upper());
            bool confirmed_usable = false;
            NlpEval at2;
            if (probe) {
                at2.grad = Vec::Zero(n);
                at2.ce = Vec::Zero(seam.me());
                at2.ci = Vec::Zero(seam.mi());
                at2.Je = SpMatRM(seam.me(), n);
                at2.Ji = SpMatRM(seam.mi(), n);
                probe_evals = 2;
                try {
                    seam.jacobians_only(at2, *probe);
                    confirmed_usable = jacobian_values_finite(at2);
                } catch (const EvaluationError &) {
                    confirmed_usable = false;
                }
            }
            if (!confirmed_usable) {
                cs.active = false;
                cs.cols = Vec();
            } else {
                const detail::ColumnScaling confirmed =
                    detail::compute_column_scaling(n, detail::abs_max_merge(at.Je, at2.Je),
                                                   detail::abs_max_merge(at.Ji, at2.Ji), rule);
                if (!confirmed.active) {
                    cs = confirmed;
                }
            }
        }
    }

    if (cs.active && !column_factors_representable(nlp_assembly, x0, cs.cols)) {
        cs.active = false;
        cs.cols = Vec();
    }

    // What the solve is told of its column factors, taken back after it, also by an exception. The
    // proximal centre of a scaled solve is in the scaled variables, so record_solve must not see
    // it.
    struct Handoff {
        SqpSolverImpl &self;
        bool fired;
        ~Handoff() {
            self.column_units_ = nullptr;
            self.column_caller_seam_ = nullptr;
            self.force_row_scaling_ = false;
            self.column_probe_evals_ = 0;
            self.column_report_set_ = false;
            self.column_report_spread_ = 1.0;
            self.column_report_min_ = 1.0;
            self.column_report_max_ = 1.0;
            if (fired) {
                self.ssn_prox_sigma_out_ = 0.0;
                self.ssn_prox_center_sigma_out_ = 0.0;
                self.ssn_prox_center_x_out_ = Vec();
                self.ssn_prox_center_lambda_out_ = Vec();
            }
        }
    };

    if (!cs.active) {
        // Not scaled. The count of evaluations and the spread are reported all the same, and the
        // decision goes into the exported warm start.
        SqpResult out;
        {
            const Handoff handoff{*this, false};
            column_probe_evals_ = probe_evals;
            column_report_set_ = true;
            column_report_spread_ = cs.spread;
            out = solve_impl(seam, nlp_assembly, x0, warm, budget);
        }
        detail::SqpWarmState &carried = detail::SqpWarmAccess::mutable_state(out.sqp_warm_start);
        carried.column_factors = Vec::Ones(n);
        carried.column_policy = policy;
        return out;
    }

    const Vec &d = cs.cols;
    auto scaled_model = std::make_shared<const detail::ColumnScaledModel>(
        nlp_assembly.model(), d, nlp_assembly.infinite_bound());
    // The scaled model has applied the caller's limit for an absent bound already. Whatever is
    // finite in it is a bound, however large it became.
    NlpModelAssembly scaled_assembly{scaled_model, std::numeric_limits<double>::infinity()};
    AssemblyEvalSeam scaled_seam{scaled_assembly};

    // The warm start in the scaled variables: x / d, and z d, as z is a component of a gradient.
    // The multipliers of the rows do not change. What belongs to another scaling is dropped, and
    // the radius too. So is a start for the interior-point engine, which is in the caller's
    // variables.
    detail::SqpWarmState scaled_warm = warm;
    if (scaled_warm.x.size() == n) {
        scaled_warm.x.array() /= d.array();
    }
    if (scaled_warm.z.size() == n) {
        scaled_warm.z.array() *= d.array();
    }
    drop_scaled_space_state(scaled_warm);
    scaled_warm.tr_radius = -1.0;
    ipqp_staged_seed_.reset();
    const Vec scaled_x0 = x0.cwiseQuotient(d);

    SqpResult out;
    {
        const Handoff handoff{*this, true};
        column_units_ = &d;
        column_caller_seam_ = &seam;
        force_row_scaling_ = opts_.column_scaling == SqpColumnScaling::kAuto;
        column_probe_evals_ = probe_evals;
        column_report_set_ = true;
        column_report_spread_ = cs.spread;
        column_report_min_ = cs.col_min;
        column_report_max_ = cs.col_max;
        out = solve_impl(scaled_seam, scaled_assembly, scaled_x0, scaled_warm, budget);
    }
    detail::SqpWarmState &carried = detail::SqpWarmAccess::mutable_state(out.sqp_warm_start);
    carried.column_factors = d;
    carried.column_policy = policy;
    return out;
}

void SqpSolverImpl::map_column_scaled_answer(SqpResult &out) {
    AssemblyEvalSeam &seam = *column_caller_seam_;
    const Vec &d = *column_units_;
    const Index n = seam.n();
    const bool feasibility_price = finish_record_.exported_feasibility_price;
    const bool x_is_finite =
        out.x.size() == n && detail::map_columns(out.x, d, detail::ColumnMap::kTimes);
    // Mapped; measured again further down where that is possible.
    bool z_is_finite = out.z.size() != n || detail::map_columns(out.z, d, detail::ColumnMap::kOver);
    const bool ask = missing_at_return_.measurable(rests_on_rows(out.status));
    if (!ask) {
        // A point where the model has just failed is not evaluated again. The measures in the
        // scaled variables are not the caller's; the values of the rows are.
        if (missing_at_return_.f) {
            out.f = std::numeric_limits<double>::quiet_NaN();
        }
        report_measured_parts(out, seam, Vec(detail::engine_rows(out).ce),
                              Vec(detail::engine_rows(out).ci), opts_.common.feasibility_tol);
    }
    const bool measurable = ask && x_is_finite &&
                            detail::engine_rows(out).lambda_e.size() == seam.me() &&
                            detail::engine_rows(out).lambda_i.size() == seam.mi();
    if (measurable) {
        // Measured anew on the caller's model, not converted from the scaled measures.
        const FinalMeasurement measured = final_measurement(
            seam, rests_on_rows(out.status), out.x, detail::engine_rows(out).lambda_e,
            detail::engine_rows(out).lambda_i, opts_.common.feasibility_tol, missing_at_return_.f,
            missing_at_return_.gradient, out.evaluation_errors);
        ++out.counters.evals_full;
        const SqpKkt &k = measured.kkt;
        // As read here, or NaN. The value in hand can differ from it by rounding if the solve has
        // scaled the objective.
        out.f = measured.ev.f;
        if (feasibility_price && out.status == SolveStatus::kInfeasible) {
            finish_record_.returned_rows = detail::linearized_rows(out.x, measured.ev);
        }
        // `finish` can have exported the bounds' multipliers of the feasibility problem. Those are
        // not in this measurement and stay the mapped ones.
        if (!feasibility_price && !finish_record_.cleared_prices && k.finite &&
            measured.gradient_measured) {
            out.z = k.z;
            z_is_finite = true; // as the sum grad L is, of which it is the bounds' part
        }
        if (k.finite) {
            record_terminal_kkt(out, k);
            const detail::DeclaredDiagnostics dd = declared_diagnostics_of(
                measured, seam, out.x, detail::engine_rows(out).lambda_e,
                detail::engine_rows(out).lambda_i, out.z, opts_.common.feasibility_tol);
            // NaN means that the solve has not measured it, and it stays NaN.
            if (!std::isnan(out.stationarity)) {
                out.stationarity = dd.stationarity;
            }
            auto &rows = detail::engine_rows(out);
            if (!std::isnan(rows.feasibility_e)) {
                rows.feasibility_e = dd.feasibility_e;
            }
            if (!std::isnan(rows.feasibility_i)) {
                rows.feasibility_i = dd.feasibility_i;
            }
            out.feasibility = detail::combine_feasibility(rows.feasibility_e, rows.feasibility_i);
            if (!std::isnan(out.complementarity)) {
                out.complementarity = dd.complementarity;
            }
        } else {
            report_measured_parts(out, seam, measured.ev.ce, measured.ev.ci,
                                  opts_.common.feasibility_tol);
        }
        // Mapped multipliers that stayed are not in the measurement, and a word needs them too.
        // Another end keeps its reason: what it has found does not rest on them.
        const bool word_without_z = !z_is_finite && (out.status == SolveStatus::kOptimal ||
                                                     out.status == SolveStatus::kAcceptable ||
                                                     out.status == SolveStatus::kInfeasible);
        if (!measured.failure.empty() || !z_is_finite) {
            settle_verdict(out, measured.verdict_measured && !word_without_z,
                           word_without_z || measured.failure.empty()
                               ? "a bound multiplier is not finite in your variables"
                               : measured.failure);
        }
    } else if (ask) {
        // It was to be measured and could not be, so no word that needs the measurement stays, and
        // the measures in hand are those of the scaled variables.
        clear_diagnostics(out);
        settle_verdict(out, false, "the returned point could not be measured in your variables");
    }
    // The warm start in the caller's variables, without what belongs to the scaled problem.
    detail::SqpWarmState &w = detail::SqpWarmAccess::mutable_state(out.sqp_warm_start);
    if (w.x.size() == n) {
        w.x.array() *= d.array();
    }
    if (w.z.size() == n) {
        w.z = detail::warm_start_prices(out.z.size() == n ? out.z : Vec(w.z.cwiseQuotient(d)));
    }
    drop_scaled_space_state(w);
    w.tr_radius = -1.0;
}

void SqpSolverImpl::finish_columns(SqpResult &out) {
    if (column_caller_seam_ == nullptr || columns_finished_) {
        confirm_status_in_caller_units(out);
        return;
    }
    // Another exception than an EvaluationError still leaves solve(). What the solve has reached is
    // kept for last_result().
    try {
        map_column_scaled_answer(out);
    } catch (...) {
        keep_interrupted_answer(std::move(out));
        throw;
    }
    columns_finished_ = true;
    confirm_status_in_caller_units(out);
}

} // namespace hven::detail
