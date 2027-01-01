// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// sqp_scaled_solve.cpp -- the solve in scaled variables, and the way back. A whole solve runs in
// it (sqp_solver.cpp). Not here: objective and row scaling, installed at the start
// (sqp_start.cpp); the column factors (compute_column_scaling) and the scaled model
// (ColumnScaledModel), which are in sqp/problem_scaling.cpp with the automatic scaling of the
// problem.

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

// True when no bound of the bridge's box (read through its absent-bound threshold, as
// ColumnScaledModel reads it) and no entry of `x0` leaves the double range on the wrong side when
// divided by its column factor `d` (column_scaling.h, OVERFLOW). A negative lower or a positive
// upper bound that overflows becomes the infinity of its own side, which is exactly a dropped
// bound, so it is not a veto; a positive lower or a negative upper bound that overflows would
// describe no point. A warm-start point is not checked: one that overflows is non-finite after
// the division and the ingest gate then starts the solve from `x0` rather than throwing.
static bool column_factors_representable(const NlpModelAssembly &bridge, const Vec &x0,
                                         const Vec &d) {
    const Vec &lower = bridge.model().lower();
    const Vec &upper = bridge.model().upper();
    const double threshold = bridge.infinite_bound();
    for (Index j = 0; j < d.size(); ++j) {
        const double lo = detail::normalize_bound(lower(j), threshold);
        const double up = detail::normalize_bound(upper(j), threshold);
        if ((std::isfinite(lo) && lo > 0.0 && !std::isfinite(lo / d(j))) ||
            (std::isfinite(up) && up < 0.0 && !std::isfinite(up / d(j))) ||
            !std::isfinite(x0(j) / d(j))) {
            return false;
        }
    }
    return true;
}

// THE CARRIED COLUMN DECISION (SqpWarmState::column_factors): usable
// when it is sized to this problem and every factor is a finite positive power of
// two inside [1/limit, limit] -- the only values the rule produces. A record that is
// not is ignored and the rule runs, so a hand-edited object can cost a probe and
// nothing else.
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

// The carried factors as the rule's own value: active iff any factor is not 1, the
// extremes and spread read over every variable (the record does not say which
// columns carried data, so the identity entries are included).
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

// ===========================================================================
// THE COLUMN LAYER'S DRIVER-SIDE HALF. detail/sqp/column_scaling.h
// describes the transformation and the rule and declares the scaled model (the code is
// in sqp/problem_scaling.cpp); this is the one entry
// that decides the factors, runs solve_impl in the scaled variables, and maps the
// answer back. It sits OUTSIDE solve_impl so that everything inside -- the trust
// region, the funnel, SOC, the elastic ladder and restoration (whose feasibility
// model is built around `bridge.model()`, here the scaled one) -- runs on ONE
// consistent problem; the only inner reads of the layer are the two hand-off
// members (sqp_solver.h).
// ===========================================================================

SqpResult SqpSolverImpl::solve_column_scaled(AssemblyEvalSeam &seam, NlpModelAssembly &bridge,
                                             const Vec &x0, const detail::SqpWarmState &warm,
                                             SolveBudget budget) {
    if (opts_.column_scaling == SqpColumnScaling::kOff) {
        return solve_impl(seam, bridge, x0, warm, budget);
    }
    const Index n = seam.n();
    // solve_impl's own refusals, handed to it unscaled so they throw as they
    // always did and the rule never evaluates a point no solve would accept.
    if (&seam.aggregate() != &bridge || x0.size() != n || !x0.allFinite() ||
        variable_fixed_at_infinity(seam.lower(), seam.upper()) >= 0) {
        return solve_impl(seam, bridge, x0, warm, budget);
    }
    // THE POINT THE RULE READS: where the ingest gate admits the solve to stand
    // (sqp_solver.h: a seeded ingest the dual clamp later degrades stands on x0).
    // warm.x when solve_impl's ingest gate would take it (a ceiling above kCold,
    // plausible dimensions, finite vectors -- `ingest_allowed` there); else x0. Either is
    // projected onto the box iff project_start_point, as solve_impl projects it.
    const bool warm_point = opts_.common.start_level != StartLevel::kCold && warm.valid &&
                            warm.x.size() == n && warm.lambda_e.size() == seam.me() &&
                            warm.lambda_i.size() == seam.mi() && warm.qp_working_set.n() == n &&
                            warm.qp_working_set.mi() == seam.mi() && warm.x.allFinite() &&
                            warm.lambda_e.allFinite() && warm.lambda_i.allFinite();
    // THE CARRIED DECISION (SqpWarmState::column_factors): a warm start the ingest
    // gate admits and that records the factors its producer ran under hands them on
    // as they are -- no probe, no rule -- so a warm chain keeps its cold root's
    // variables. Anything else runs the rule.
    detail::ColumnScaling cs;
    Index probe_evals = 0;
    // The carried record is also refused when the scaled start point or scaled warm
    // vectors it would produce are not all finite: a warm start degrades to the rule,
    // it never throws.
    // THE POLICY THIS SOLVE WOULD RUN THE RULE UNDER, which a carried decision must match: the
    // mode, the gate and the factor limit as the rule receives them, the no-data floor. A record
    // made under any other policy (or under none: a hand-built one) is not taken -- the rule runs,
    // with its confirmation read -- so a decision never outlives the settings that justified it.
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
        use_carried = x0.cwiseQuotient(f).allFinite() && warm.x.cwiseQuotient(f).allFinite() &&
                      (warm.z.size() != n || warm.z.cwiseProduct(f).allFinite());
    }
    if (use_carried) {
        cs = carried_column_scaling(warm.column_factors);
    } else {
        Vec x_rule = warm_point ? warm.x : x0;
        // Projected as solve_impl projects the point it stands on: x0, and since 0.2.2 warm.x.
        if (opts_.project_start_point) {
            x_rule = x_rule.cwiseMax(seam.lower()).cwiseMin(seam.upper());
        }
        // THE JACOBIANS ALONE -- the rule reads nothing else -- through the moment the
        // warm-start probe uses, and counted as that probe is: one `evals_values`,
        // charged by solve_impl before its emission (column_probe_evals_).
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
        // THE CONFIRMATION READ (column_scaling.h): a rule that would install factors is
        // re-run on the entrywise max of this read and one at column_probe_point. If that
        // does not fire, the spread was the start point's (a column small only because its
        // variable sits near a zero of its derivatives), not the problem's: nothing is
        // installed. If it does, the one-point factors stand unchanged. Charged as the
        // first probe is.
        if (cs.active) {
            // A confirmation that cannot be made is a veto: no finite probe point, a read
            // that throws EvaluationError (the model valid at the start but not here), or a
            // read with a non-finite stored Jacobian entry. Only the model's own
            // EvaluationError is caught; the attempted read is charged either way.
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

    // THE SCALED PROBLEM MUST STAY REPRESENTABLE (column_scaling.h, OVERFLOW): a factor set
    // under which a positive lower or a negative upper bound, or x0, divided by its factor leaves
    // the double range is not installed, as a confirmation that cannot be made is not. Such a
    // bound would otherwise become an infinity on the wrong side, which describes no point, and
    // such an x0 a non-finite one (which the solve refuses).
    if (cs.active && !column_factors_representable(bridge, x0, cs.cols)) {
        cs.active = false;
        cs.cols = Vec();
    }

    // THE HAND-OFF, for exactly the length of the inner call, a throw included. The
    // SSN prox block record_solve attaches from the four members below holds
    // scaled-space vectors on a fired solve, so it is cleared here too.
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
        // NOT SCALED: the kOff solve, plus the probe's count (0 on a carried
        // decision) and the spread the rule read; the decision rides the export.
        SqpResult out;
        {
            const Handoff handoff{*this, false};
            column_probe_evals_ = probe_evals;
            column_report_set_ = true;
            column_report_spread_ = cs.spread;
            out = solve_impl(seam, bridge, x0, warm, budget);
        }
        detail::SqpWarmState &carried = detail::SqpWarmAccess::mutable_state(out.sqp_warm_start);
        carried.column_factors = Vec::Ones(n);
        carried.column_policy = policy;
        return out;
    }

    const Vec &d = cs.cols;
    auto scaled_model = std::make_shared<const detail::ColumnScaledModel>(bridge.model(), d,
                                                                          bridge.infinite_bound());
    // THE SCALED BOX IS ALREADY READ: the scaled model divides the box as the
    // caller's threshold reads it, so an absent side is an infinity and stays one;
    // a finite scaled bound is a real one however large, and the scaled bridge
    // takes every finite value as real.
    NlpModelAssembly scaled_bridge{scaled_model, std::numeric_limits<double>::infinity()};
    AssemblyEvalSeam scaled_seam{scaled_bridge};

    // THE WARM START, IN: x~ = x / d and z~ = z * d (a bound price is a gradient
    // coordinate); the row prices are unchanged because no row is scaled here.
    // Everything that lives in the scaled space -- the radius, the funnel width,
    // the regularization pair, the hot factorization, the prox block -- is not
    // carried (the row layer's own ingest refusal, for the same reasons), and
    // neither is a payload's interior-point tier seed, which is built in the
    // caller's variables: the tier cold-starts.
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
        out = solve_impl(scaled_seam, scaled_bridge, scaled_x0, scaled_warm, budget);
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
    if (out.x.size() == n) {
        out.x.array() *= d.array();
    }
    // The bound price, mapped; replaced below where it is re-measured.
    if (out.z.size() == n) {
        out.z.array() /= d.array();
    }
    const bool ask = missing_at_return_.measurable(rests_on_rows(out.status));
    if (!ask) {
        // A POINT THAT HAS JUST FAILED IS NOT EVALUATED AGAIN, and what was measured in the scaled
        // variables is not the caller's. The row values are: they are read in the caller's box.
        if (missing_at_return_.f) {
            out.f = std::numeric_limits<double>::quiet_NaN();
        }
        report_measured_parts(out, seam, Vec(detail::engine_rows(out).ce),
                              Vec(detail::engine_rows(out).ci), opts_.common.feasibility_tol);
    }
    const bool measurable = ask && out.x.size() == n && out.x.allFinite() &&
                            detail::engine_rows(out).lambda_e.size() == seam.me() &&
                            detail::engine_rows(out).lambda_i.size() == seam.mi();
    if (measurable) {
        // RE-MEASURED ON THE CALLER'S MODEL at the returned point and prices, so the
        // terminal residuals and the bound prices describe the problem the caller
        // posed rather than being mapped back through the factors.
        const FinalMeasurement measured = final_measurement(
            seam, rests_on_rows(out.status), out.x, detail::engine_rows(out).lambda_e,
            detail::engine_rows(out).lambda_i, opts_.common.feasibility_tol, missing_at_return_.f,
            missing_at_return_.gradient, out.evaluation_errors);
        ++out.counters.evals_full;
        const SqpKkt &k = measured.kkt;
        // The value read here, or NaN: the held one is the caller's to rounding only where the
        // solve scaled the objective.
        out.f = measured.ev.f;
        if (feasibility_price && out.status == SolveStatus::kInfeasible) {
            finish_record_.returned_rows = detail::linearized_rows(out.x, measured.ev);
        }
        // THE BOUND PRICE FOLLOWS WHAT finish EXPORTED: the feasibility problem's own
        // price (finish's note on the adopting restoration exits, every status) is
        // not a measurement of this model, so it stays the mapped one; grad L's is
        // re-measured, and stays the mapped one where the measurement had no gradient to
        // form it with.
        if (!feasibility_price && !finish_record_.cleared_prices && k.finite &&
            measured.gradient_measured) {
            out.z = k.z;
        }
        if (k.finite) {
            record_terminal_kkt(out, k);
            const detail::DeclaredDiagnostics dd = declared_diagnostics_of(
                measured, seam, out.x, detail::engine_rows(out).lambda_e,
                detail::engine_rows(out).lambda_i, out.z, opts_.common.feasibility_tol);
            // Each shared diagnostic is replaced only where the inner solve MEASURED it:
            // a NaN there means unmeasured (sqp_solver_types.h) and stays NaN.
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
        if (!measured.failure.empty()) {
            settle_verdict(out, measured.verdict_measured, measured.failure);
        }
    }
    // THE EXPORTED WARM START, in the caller's variables, stripped of the
    // scaled-space state its ingest would refuse anyway.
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
        hold_word_in_caller_units(out);
        return;
    }
    // An exception of another type that this last evaluation throws still leaves
    // solve(); what the solve had reached is kept for last_result().
    try {
        map_column_scaled_answer(out);
    } catch (...) {
        keep_interrupted_answer(std::move(out));
        throw;
    }
    columns_finished_ = true;
    hold_word_in_caller_units(out);
}

} // namespace hven::detail
