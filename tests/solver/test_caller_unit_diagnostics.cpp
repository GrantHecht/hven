// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// EVERY CARRIER OF A SOLVE'S DIAGNOSTICS IS IN THE CALLER'S VARIABLES, under every scaling
// (M8 API round). The carriers: the callback event, the history record's caller-unit members
// (which the trace `iter` line prints: the trace emits the record object itself), the
// best-iterate snapshot and the primary result.
//
// THE CHECK IS INDEPENDENT. Each expected value is recomputed here, from the caller's own
// problem data (HS071's gradient, rows and Jacobian, evaluated at the carrier's own x) and the
// carrier's own exported multipliers, by a reference written in this file from the contract in
// solver/solve_result.h -- not by calling the library's diagnostics helper, which is what the
// carriers themselves call and so could not tell a wrong input from a right one.
//
// Before this round a column-scaled SQP solve's events and best iterate reported stationarity
// measured in the engine's scaled variables (4x the caller's value on HS071 under row+column
// scaling); Callback.SqpEventRowsEqualHistoryInCallerUnits ran row scaling alone, where the
// column map is the identity, and so could not see it.

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/detail/warmstart/sqp_warm_access.h>
#include <hven/detail/warmstart/sqp_warm_state.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/ipm/ipm_solver_types.h>
#include <hven/model/problem.h>
#include <hven/solver/solve_result.h>
#include <hven/sqp/sqp_solver.h>
#include <hven/sqp/sqp_solver_types.h>

#include "model/support/hs071_problem.h"

namespace {

using Eigen::VectorXd;
using hven::CallbackAction;
using hven::Index;
using hven::IterationEvent;
using hven::IterationPayload;
using hven::IterationSnapshot;
using hven::Problem;
using hven::SolveResult;
using hven::SolveStatus;
using hven::SqpColumnScaling;
using hven::SqpOptions;
using hven::SqpResult;
using hven::SqpSolver;
using hven::Verbosity;
using hven_model_tests::hs071_start;
using hven_model_tests::Hs071Problem;

// ---------------------------------------------------------------------------
// The caller's problem, evaluated by hand.
// ---------------------------------------------------------------------------
struct CallerData {
    VectorXd grad_lag; // grad f + J^T lambda, row space (L = f + lambda^T g)
    VectorXd g;        // row values
    VectorXd xl, xu, gl, gu;
};

CallerData caller_data(const VectorXd &x, const VectorXd &lambda) {
    const Hs071Problem p;
    CallerData d;
    d.xl.resize(4);
    d.xu.resize(4);
    d.gl.resize(2);
    d.gu.resize(2);
    p.bounds(d.xl, d.xu, d.gl, d.gu);
    VectorXd grad(4);
    p.eval_grad_f(x, grad);
    d.g.resize(2);
    p.eval_g(x, d.g);
    VectorXd v(8);
    p.eval_jacobian(x, v);
    // Rows 0 and 1 are dense over the four variables (the fixture's structure).
    d.grad_lag = grad;
    for (int j = 0; j < 4; ++j) {
        d.grad_lag[j] += v[j] * lambda[0] + v[4 + j] * lambda[1];
    }
    return d;
}

struct Expected {
    double stationarity = 0.0;
    double feasibility = 0.0;
    double complementarity = 0.0;
};

// THE SHARED DIAGNOSTICS, from the contract in solver/solve_result.h (BOUNDS): row 0 is the
// lower-bounded inequality g0 >= 25, row 1 the equality g1 = 40; the box is finite on both sides.
// `activity_tol` is the SQP's attribution tolerance (CommonOptions::feasibility_tol); nullopt is
// the interior-point engine's by-sign split.
Expected shared_diagnostics(const VectorXd &x, const VectorXd &lambda, const VectorXd &z,
                            std::optional<double> activity_tol) {
    const CallerData d = caller_data(x, lambda);
    Expected e;
    const double viol0 = std::max(0.0, d.gl[0] - d.g[0]);
    e.feasibility = std::max(std::abs(d.g[1] - d.gl[1]), viol0);
    e.complementarity = std::abs(lambda[0] * (d.gl[0] - d.g[0]));
    for (int j = 0; j < 4; ++j) {
        e.feasibility = std::max({e.feasibility, d.xl[j] - x[j], x[j] - d.xu[j]});
        double sign_violation = 0.0;
        bool attributed = false;
        if (activity_tol) {
            const bool at_l = x[j] - d.xl[j] <= *activity_tol;
            const bool at_u = d.xu[j] - x[j] <= *activity_tol;
            if (at_l != at_u) {
                attributed = true;
                const double dist = at_l ? x[j] - d.xl[j] : d.xu[j] - x[j];
                e.complementarity = std::max(e.complementarity, std::abs(z[j] * dist));
                sign_violation = at_l ? std::max(-z[j], 0.0) : std::max(z[j], 0.0);
            }
        }
        if (!attributed) {
            e.complementarity =
                std::max({e.complementarity, std::abs(std::max(z[j], 0.0) * (x[j] - d.xl[j])),
                          std::abs(std::max(-z[j], 0.0) * (d.xu[j] - x[j]))});
        }
        e.stationarity = std::max({e.stationarity, std::abs(d.grad_lag[j] - z[j]), sign_violation});
    }
    return e;
}

// THE SQP'S OWN CONVERGENCE MEASURES (the history record's `*_caller` members), from the
// engine's KKT reading: stationarity is the projected Lagrangian gradient (bound activity at
// `activity_tol`, the caller's units), feasibility the row and box violation, complementarity
// the inequality rows' products alone (no bound term), each price against its row's slack on the
// FEASIBLE side only (one-sided: a violated row is charged to feasibility, not here). Measured at
// the prices the record's event exports (the unswept ones).
Expected sqp_record_measures(const VectorXd &x, const VectorXd &lambda, double activity_tol) {
    const CallerData d = caller_data(x, lambda);
    Expected e;
    e.feasibility = std::max(std::abs(d.g[1] - d.gl[1]), std::max(0.0, d.gl[0] - d.g[0]));
    e.complementarity = std::abs(lambda[0]) * std::max(0.0, d.g[0] - d.gl[0]);
    for (int j = 0; j < 4; ++j) {
        e.feasibility = std::max({e.feasibility, d.xl[j] - x[j], x[j] - d.xu[j]});
        const bool at_l = x[j] - d.xl[j] <= activity_tol;
        const bool at_u = d.xu[j] - x[j] <= activity_tol;
        const double g = d.grad_lag[j];
        const double s = at_l && at_u ? 0.0
                         : at_l       ? std::max(0.0, -g)
                         : at_u       ? std::max(0.0, g)
                                      : std::abs(g);
        e.stationarity = std::max(e.stationarity, s);
    }
    return e;
}

// Equal to the round-off of a mapped quantity. A column factor left in a value moves it by
// that factor (4x on HS071's start under kAlways), far outside this.
void expect_close(double got, double want, const std::string &what) {
    EXPECT_NEAR(got, want, 1e-7 * (1.0 + std::abs(want))) << what;
}

void expect_carrier(double stat, double feas, double comp, const Expected &want,
                    const std::string &where) {
    expect_close(stat, want.stationarity, where + " stationarity");
    expect_close(feas, want.feasibility, where + " feasibility");
    expect_close(comp, want.complementarity, where + " complementarity");
}

bool bit_equal(const VectorXd &a, const VectorXd &b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (Index i = 0; i < a.size(); ++i) {
        if (std::bit_cast<std::uint64_t>(a[i]) != std::bit_cast<std::uint64_t>(b[i])) {
            return false;
        }
    }
    return true;
}

bool same_scalar(double a, double b) {
    return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b);
}

struct Mode {
    const char *name;
    bool rows;
    SqpColumnScaling columns;
};

constexpr Mode kModes[] = {
    {"unscaled", false, SqpColumnScaling::kOff},
    {"rows", true, SqpColumnScaling::kOff},
    {"columns", false, SqpColumnScaling::kAlways},
    {"rows+columns", true, SqpColumnScaling::kAlways},
};

SqpOptions sqp_options(const Mode &m) {
    SqpOptions o;
    o.common.verbosity = Verbosity::kSilent;
    o.row_scaling = m.rows;
    o.column_scaling = m.columns;
    return o;
}

void expect_scaling_premise(const SqpResult &r, const Mode &m) {
    ASSERT_EQ(r.scaling.columns_active, m.columns == SqpColumnScaling::kAlways)
        << "fixture premise: the column layer must engage exactly when asked";
    if (r.scaling.columns_active) {
        ASSERT_TRUE(r.scaling.column_min != 1.0 || r.scaling.column_max != 1.0)
            << "fixture premise: non-unit column factors, or the column map is the identity "
               "and this test proves nothing about it";
    }
    if (m.rows) {
        ASSERT_TRUE(r.scaling.active);
        ASSERT_NE(r.scaling.objective, 1.0) << "fixture premise: a non-unit objective factor";
    }
}

} // namespace

// The events, the history records (= the trace `iter` lines) and the primary of a full solve.
// On this fixture the SQP's one-sided record measure reads 0 on every record (the inequality row is
// approached from its violated side), so the record comparison below does not exercise the unit
// mapping of a non-zero value; that mapping is asserted in the ProblemScalingRoundTrip circle test.
TEST(CallerUnitDiagnostics, SqpEventsRecordsAndResultUnderEveryScaling) {
    for (const Mode &m : kModes) {
        SCOPED_TRACE(m.name);
        const SqpOptions o = sqp_options(m);
        SqpSolver solver(o);
        std::vector<IterationSnapshot> seen;
        solver.set_iteration_callback(
            [&](const IterationEvent &ev) {
                seen.push_back(hven::snapshot(ev));
                return CallbackAction::kContinue;
            },
            IterationPayload::kAll);
        Problem problem(std::make_shared<Hs071Problem>());
        const SqpResult r = solver.solve(problem, hs071_start());
        ASSERT_EQ(r.status, SolveStatus::kOptimal) << r.message;
        expect_scaling_premise(r, m);
        ASSERT_EQ(seen.size(), r.history.size());
        ASSERT_GT(seen.size(), 2u);
        const double tol = o.common.feasibility_tol;
        for (std::size_t k = 0; k < seen.size(); ++k) {
            const IterationSnapshot &e = seen[k];
            const std::string where = "row " + std::to_string(k);
            ASSERT_EQ(e.x.size(), 4) << where;
            ASSERT_EQ(e.lambda.size(), 2) << where;
            ASSERT_EQ(e.z.size(), 4) << where;
            expect_carrier(e.stationarity, e.feasibility, e.complementarity,
                           shared_diagnostics(e.x, e.lambda, e.z, tol), where + " event");
            const hven::IterationRecord &rec = r.history[k];
            expect_carrier(rec.stationarity_caller, rec.feasibility_caller,
                           rec.complementarity_caller, sqp_record_measures(e.x, e.lambda, tol),
                           where + " record");
        }
        expect_carrier(r.stationarity, r.feasibility, r.complementarity,
                       shared_diagnostics(r.x, r.lambda, r.z, tol), "primary");
    }
}

// The best-iterate snapshot, returned (kStopReturnBest) and not returned (a capped solve with a
// callback armed), and the primary of a returned best. Where the best and the primary describe
// one (x, lambda, z, g) exactly, their diagnostics are one stored value.
TEST(CallerUnitDiagnostics, SqpBestIterateAndReturnedPrimaryUnderEveryScaling) {
    for (const Mode &m : kModes) {
        for (const Index stop_at : {2, 4}) {
            SCOPED_TRACE(std::string(m.name) + " stop at " + std::to_string(stop_at));
            const SqpOptions o = sqp_options(m);
            const double tol = o.common.feasibility_tol;
            SqpSolver solver(o);
            solver.set_iteration_callback(
                [&](const IterationEvent &ev) {
                    return ev.iteration == stop_at ? CallbackAction::kStopReturnBest
                                                   : CallbackAction::kContinue;
                },
                IterationPayload::kScalars);
            Problem problem(std::make_shared<Hs071Problem>());
            const SqpResult r = solver.solve(problem, hs071_start());
            ASSERT_EQ(r.status, SolveStatus::kInterrupted) << r.message;
            expect_scaling_premise(r, m);
            ASSERT_TRUE(r.returned_best_iterate);
            ASSERT_TRUE(r.best_iterate.has_value());
            const IterationSnapshot &b = *r.best_iterate;
            expect_carrier(b.stationarity, b.feasibility, b.complementarity,
                           shared_diagnostics(b.x, b.lambda, b.z, tol), "returned best");
            expect_carrier(r.stationarity, r.feasibility, r.complementarity,
                           shared_diagnostics(r.x, r.lambda, r.z, tol), "primary");
            if (bit_equal(r.x, b.x) && bit_equal(r.lambda, b.lambda) && bit_equal(r.z, b.z) &&
                bit_equal(r.g, b.g)) {
                EXPECT_TRUE(same_scalar(r.stationarity, b.stationarity));
                EXPECT_TRUE(same_scalar(r.feasibility, b.feasibility));
                EXPECT_TRUE(same_scalar(r.complementarity, b.complementarity));
            }
        }
        {
            SCOPED_TRACE(std::string(m.name) + " capped");
            SqpOptions o = sqp_options(m);
            o.common.max_iterations = 3;
            SqpSolver solver(o);
            solver.set_iteration_callback(
                [](const IterationEvent &) { return CallbackAction::kContinue; },
                IterationPayload::kScalars);
            Problem problem(std::make_shared<Hs071Problem>());
            const SqpResult r = solver.solve(problem, hs071_start());
            ASSERT_EQ(r.status, SolveStatus::kIterationLimit) << r.message;
            ASSERT_FALSE(r.returned_best_iterate);
            ASSERT_TRUE(r.best_iterate.has_value());
            const IterationSnapshot &b = *r.best_iterate;
            expect_carrier(b.stationarity, b.feasibility, b.complementarity,
                           shared_diagnostics(b.x, b.lambda, b.z, o.common.feasibility_tol),
                           "unreturned best");
        }
    }
}

// A BEST ITERATE WHOSE PRICES THE EXPORT'S SIGN REPAIR MOVES. A carried (kWarm) warm start is
// not sign-clamped on ingest, so a wrong-signed inequality price planted at HS071's optimum (row 0
// is active there, so the ingest's complementarity repair keeps it) reaches row 0: the event
// exports it as the engine holds it, the best iterate exports it swept to 0. Each carrier's
// diagnostics are measured at the prices IT exports -- the best's at the swept ones.
TEST(CallerUnitDiagnostics, SqpBestIterateIsMeasuredAtItsSweptPrices) {
    for (const Mode &m : kModes) {
        SCOPED_TRACE(m.name);
        const SqpOptions o = sqp_options(m);
        const double tol = o.common.feasibility_tol;
        Problem problem(std::make_shared<Hs071Problem>());
        SqpSolver cold_solver(o);
        const SqpResult cold = cold_solver.solve(problem, hs071_start());
        ASSERT_EQ(cold.status, SolveStatus::kOptimal) << cold.message;
        hven::SqpWarmStart warm = cold.sqp_warm_start;
        hven::detail::SqpWarmState &state = hven::detail::SqpWarmAccess::mutable_state(warm);
        ASSERT_EQ(state.lambda_i.size(), 1);
        state.lambda_i[0] = -0.5; // wrong-signed: the repair clears a negative engine price
        SqpSolver solver(o);
        std::vector<IterationSnapshot> seen;
        solver.set_iteration_callback(
            [&](const IterationEvent &ev) {
                seen.push_back(hven::snapshot(ev));
                return CallbackAction::kStopReturnBest;
            },
            IterationPayload::kAll);
        const SqpResult r = solver.solve(problem, cold.x, warm);
        ASSERT_EQ(r.status, SolveStatus::kInterrupted) << r.message;
        ASSERT_TRUE(r.returned_best_iterate);
        ASSERT_TRUE(r.best_iterate.has_value());
        ASSERT_EQ(seen.size(), 1u);
        const IterationSnapshot &e = seen.front();
        const IterationSnapshot &b = *r.best_iterate;
        ASSERT_EQ(b.iteration, 0);
        // Premise: the sweep moved the best's row-0 price and nothing else.
        ASSERT_GT(e.lambda[0], 0.0) << "fixture premise: a wrong-signed (caller sign) price";
        ASSERT_EQ(b.lambda[0], 0.0);
        ASSERT_TRUE(bit_equal(e.x, b.x));
        expect_carrier(e.stationarity, e.feasibility, e.complementarity,
                       shared_diagnostics(e.x, e.lambda, e.z, tol), "event (unswept)");
        expect_carrier(b.stationarity, b.feasibility, b.complementarity,
                       shared_diagnostics(b.x, b.lambda, b.z, tol), "best (swept)");
        EXPECT_GT(std::abs(e.stationarity - b.stationarity), 1e-3)
            << "non-vacuous: the two price vectors give different stationarities";
        expect_carrier(r.stationarity, r.feasibility, r.complementarity,
                       shared_diagnostics(r.x, r.lambda, r.z, tol), "primary");
    }
}

// The interior-point engine's one scaling, the objective factor: events, a returned and an
// unreturned best, and the primary, against the by-sign split.
TEST(CallerUnitDiagnostics, IpmCarriersUnderObjectiveScale) {
    for (const double scale : {1.0, 7.0}) {
        SCOPED_TRACE("objective_scale " + std::to_string(scale));
        hven::IpmOptions o;
        o.common.verbosity = Verbosity::kSilent;
        o.objective_scale = scale;
        std::vector<IterationSnapshot> seen;
        hven::IpmSolver solver(o);
        solver.set_iteration_callback(
            [&](const IterationEvent &ev) {
                seen.push_back(hven::snapshot(ev));
                return ev.iteration == 4 ? CallbackAction::kStopReturnBest
                                         : CallbackAction::kContinue;
            },
            IterationPayload::kAll);
        Problem problem(std::make_shared<Hs071Problem>());
        const hven::IpmResult r = solver.solve(problem, hs071_start());
        ASSERT_EQ(r.status, SolveStatus::kInterrupted) << r.message;
        ASSERT_TRUE(r.returned_best_iterate);
        ASSERT_TRUE(r.best_iterate.has_value());
        ASSERT_GT(seen.size(), 2u);
        for (const IterationSnapshot &e : seen) {
            if (e.recovering) {
                continue;
            }
            expect_carrier(e.stationarity, e.feasibility, e.complementarity,
                           shared_diagnostics(e.x, e.lambda, e.z, std::nullopt),
                           "event " + std::to_string(e.event_index));
        }
        const IterationSnapshot &b = *r.best_iterate;
        expect_carrier(b.stationarity, b.feasibility, b.complementarity,
                       shared_diagnostics(b.x, b.lambda, b.z, std::nullopt), "returned best");
        expect_carrier(r.stationarity, r.feasibility, r.complementarity,
                       shared_diagnostics(r.x, r.lambda, r.z, std::nullopt), "primary");
    }
}
