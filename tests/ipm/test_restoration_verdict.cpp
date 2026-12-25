// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// A restoration phase's convergence is never the solve's. A nested l1 phase starts with elastic
// variables that close the violated rows, so its first point can already pass the phase's own
// convergence test. Before 0.2.3 that verdict could leave the solve as kOptimal or kAcceptable:
//   - from the check at the end of the iteration that ENTERS the phase, whose row already holds
//     the phase's residuals;
//   - from the check at the start of the phase's first iteration, whose stationarity leaves out
//     the objective: also a false verdict at a point within the feasibility tolerance.
// The tests compute the original problem's violation and stationarity from the returned point,
// never from the result's own residual fields.
//
// Also here: which row and which claim a `return_best` exit reports after a phase that returned.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/core/errors.h>
#include <hven/detail/model/nlp_adapter.h>
#include <hven/detail/model/non_linear_program.h>
#include <hven/detail/model/problem_access.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>
#include <hven/model/problem.h>

#include "support/ipm_v020_search.h" // NOLINT(build/include_subdir)

namespace {

using hven::SolveStatus;

// min b x + x^2/2  s.t.  x^2 + v <= 0 (or = 0). No feasible point for v > 0; the violation is
// smallest at x = 0.
struct ShiftedSquare final : hven::Nlp {
    double b, v;
    bool equality;
    ShiftedSquare(double b_, double v_, bool equality_ = false)
        : b(b_), v(v_), equality(equality_) {}
    hven::NlpDimensions dimensions() const override { return {1, 1, 1, 1}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl << -inf;
        xu << inf;
        gl << (equality ? 0.0 : -inf);
        gu << 0.0;
    }
    double eval_f(hven::ConstVecRef x) const override { return b * x[0] + 0.5 * x[0] * x[0]; }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override { g << b + x[0]; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g << x[0] * x[0] + v; }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef a) const override { a << 2.0 * x[0]; }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_hessian(hven::ConstVecRef, double sigma, hven::ConstVecRef lambda,
                      hven::VecRef h) const override {
        h << sigma + 2.0 * lambda[0];
    }
    std::string name() const override { return "ShiftedSquare"; }

    double violation(const Eigen::VectorXd &x) const {
        const double c = x[0] * x[0] + v;
        return equality ? std::abs(c) : std::max(c, 0.0);
    }
    double stationarity(const Eigen::VectorXd &x, const Eigen::VectorXd &lambda) const {
        return std::abs(b + x[0] + 2.0 * x[0] * lambda[0]);
    }
};

// The row x^2 + v <= 0 (or = 0) `copies` times, x >= -1, f = x^2/2. Every violation is v at x = 0.
struct RepeatedSquare final : hven::Nlp {
    int copies;
    double v;
    bool equality;
    RepeatedSquare(int copies_, double v_, bool equality_ = false)
        : copies(copies_), v(v_), equality(equality_) {}
    hven::NlpDimensions dimensions() const override { return {1, copies, copies, 1}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl << -1.0;
        xu << inf;
        gl.setConstant(equality ? 0.0 : -inf);
        gu.setZero();
    }
    double eval_f(hven::ConstVecRef x) const override { return 0.5 * x[0] * x[0]; }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override { g << x[0]; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g.setConstant(x[0] * x[0] + v);
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        for (int i = 0; i < copies; ++i)
            r[i] = i;
        c.setZero();
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef a) const override {
        a.setConstant(2.0 * x[0]);
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_hessian(hven::ConstVecRef, double sigma, hven::ConstVecRef lambda,
                      hven::VecRef h) const override {
        h << sigma + 2.0 * lambda.sum();
    }
    std::string name() const override { return "RepeatedSquare"; }
};

// `inner`, except that its rows cannot be evaluated for the next `refusals` calls.
struct RefusesRows final : hven::Nlp {
    RepeatedSquare inner;
    mutable int refusals = 0;
    mutable int refused = 0;
    RefusesRows(int copies, double v) : inner(copies, v) {}
    hven::NlpDimensions dimensions() const override { return inner.dimensions(); }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        inner.bounds(xl, xu, gl, gu);
    }
    double eval_f(hven::ConstVecRef x) const override { return inner.eval_f(x); }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        inner.eval_grad_f(x, g);
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        if (refusals > 0) {
            --refusals;
            ++refused;
            throw hven::EvaluationError("the rows cannot be evaluated here");
        }
        inner.eval_g(x, g);
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        inner.jacobian_structure(r, c);
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef a) const override {
        inner.eval_jacobian(x, a);
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        inner.hessian_structure(r, c);
    }
    void eval_hessian(hven::ConstVecRef x, double sigma, hven::ConstVecRef lambda,
                      hven::VecRef h) const override {
        inner.eval_hessian(x, sigma, lambda, h);
    }
    std::string name() const override { return "RefusesRows"; }
};

// Waechter & Biegler's 2000 example: min x0 s.t. x0^2 - x1 = 1, x0 - x2 = 1/2, x1, x2 >= 0.
struct WaechterBiegler final : hven::Nlp {
    hven::NlpDimensions dimensions() const override { return {3, 2, 4, 1}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl << -inf, 0.0, 0.0;
        xu.setConstant(inf);
        gl << 1.0, 0.5;
        gu << 1.0, 0.5;
    }
    double eval_f(hven::ConstVecRef x) const override { return x[0]; }
    void eval_grad_f(hven::ConstVecRef, hven::VecRef g) const override { g << 1.0, 0.0, 0.0; }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g << x[0] * x[0] - x[1], x[0] - x[2];
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0, 1, 1;
        c << 0, 1, 0, 2;
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef a) const override {
        a << 2.0 * x[0], -1.0, 1.0, -1.0;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef lambda,
                      hven::VecRef h) const override {
        h << 2.0 * lambda[0];
    }
    std::string name() const override { return "WaechterBiegler"; }

    static double violation(const Eigen::VectorXd &x) {
        return std::max(std::abs(x[0] * x[0] - x[1] - 1.0), std::abs(x[0] - x[2] - 0.5));
    }
};

hven::IpmOptions quiet(double optimality_tol, double feasibility_tol) {
    hven::IpmOptions o;
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.common.optimality_tol = optimality_tol;
    o.common.feasibility_tol = feasibility_tol;
    return o;
}

hven::IpmResult solve(const hven::IpmOptions &o, const std::shared_ptr<hven::Nlp> &nlp,
                      const Eigen::VectorXd &start, const hven::IterationCallback &cb = nullptr) {
    hven::IpmSolver solver(o);
    if (cb)
        solver.set_iteration_callback(cb);
    hven::Problem problem(nlp);
    return solver.solve(problem, start);
}

// Options and callback that put a solve of RefusesRows from x = 0 into nested restoration after its
// first iteration's line search, whatever the linear solver: every trial of that search is refused,
// and the search is the plain backtracking one, so their number is fixed. The slack starts at
// 0.05 * tol. With a row value of v = 0.9999 * tol the entry's violation is then 1.05 * tol: above
// the tolerance, so the start is not converged, and below v / 0.9, so no point of the phase can
// lower it by the tenth that a return asks for (the smallest violation is v). The phase has to end
// where it converges.
constexpr int kRefusedTrials = 3;

hven::IpmOptions entering_restoration(hven::IpmOptions o, double tol) {
    o.bound_push = 0.05 * tol;
    o.experimental.set("ipm.line_search_alpha_min", "false");
    o.advanced.max_line_search_backtracks = kRefusedTrials - 1;
    return o;
}

hven::IterationCallback refuse_first_search(const std::shared_ptr<RefusesRows> &nlp) {
    return [nlp](const hven::IterationEvent &e) {
        if (e.iteration == 0)
            nlp->refusals = kRefusedTrials;
        return hven::CallbackAction::kContinue;
    };
}

// The solve's teardown turns a converged verdict that arrives while a phase is active into kStalled
// with this text. It is a second line of defence: a solve that reports it got past a check that
// should have held the phase's verdict, and no solve here may.
bool ended_by_teardown(const hven::IpmResult &r) {
    return r.message.find("converged without returning to the original problem") !=
           std::string::npos;
}

bool success(SolveStatus s) { return s == SolveStatus::kOptimal || s == SolveStatus::kAcceptable; }

// The smallest case: violation 1e-3 at every point near the start, a thousand times the
// feasibility tolerance and ten times the phase's failure threshold, so the phase's
// classification is kInfeasible. Before 0.2.3: kOptimal after 3 iterations.
TEST(RestorationVerdict, AConvergedFirstPhasePointIsNotAnOptimalInfeasiblePoint) {
    const auto nlp = std::make_shared<ShiftedSquare>(0.0, 1e-3);
    const hven::IpmResult r = solve(quiet(1.0, 1e-6), nlp, Eigen::VectorXd::Zero(1));
    EXPECT_GE(r.counters.restoration_entries, 1);
    EXPECT_EQ(r.status, SolveStatus::kInfeasible) << r.message;
    EXPECT_EQ(r.stop_reason, hven::StopReason::kRestorationLocallyInfeasible);
    EXPECT_NEAR(nlp->violation(r.x), 1e-3, 1e-6);
}

// The same exits through the acceptable tier: the convergence tolerances are out of reach, the
// acceptable ones are the loose ones of the case above and the window is one iterate long.
TEST(RestorationVerdict, AnAcceptableFirstPhasePointIsNotAnAcceptableInfeasiblePoint) {
    const auto nlp = std::make_shared<ShiftedSquare>(0.0, 1e-3);
    hven::IpmOptions o = quiet(1e-6, 1e-6);
    o.termination.acceptable_stationarity_tol = 1.0;
    o.termination.acceptable_complementarity_tol = 1.0;
    o.termination.acceptable_equality_tol = 1e-6;
    o.termination.acceptable_inequality_tol = 1e-6;
    o.termination.acceptable_iterations = 1;
    const hven::IpmResult r = solve(o, nlp, Eigen::VectorXd::Zero(1));
    EXPECT_GE(r.counters.restoration_entries, 1);
    EXPECT_EQ(r.status, SolveStatus::kInfeasible) << r.message;
    EXPECT_NEAR(nlp->violation(r.x), 1e-3, 1e-6);
}

// The first case with a violation of 1e-5: ten times the feasibility tolerance, within the phase's
// failure threshold (a hundred times it). The phase's next converged point then tightens the
// phase's tolerances instead of classifying it, and that verdict is not the solve's either: the
// phase goes on, converges again and ends kInfeasible, the violation being above the tightened
// threshold.
TEST(RestorationVerdict, AConvergedPhasePointThatTightensThePhaseIsNotTheSolvesVerdict) {
    const auto nlp = std::make_shared<ShiftedSquare>(0.0, 1e-5);
    hven::IpmOptions o = quiet(1.0, 1e-6);
    o.termination.acceptable_equality_tol = 1e-6;
    o.termination.acceptable_inequality_tol = 1e-6;
    const hven::IpmResult r = solve(o, nlp, Eigen::VectorXd::Zero(1));
    EXPECT_GE(r.counters.restoration_entries, 1);
    EXPECT_EQ(r.status, SolveStatus::kInfeasible) << r.message;
    EXPECT_EQ(r.stop_reason, hven::StopReason::kRestorationLocallyInfeasible);
    EXPECT_NEAR(nlp->violation(r.x), 1e-5, 1e-8);
}

// The phase's stationarity does not contain the objective gradient. With equal tolerances of 1
// the start is within the feasibility tolerance and far from stationary (|b| > 1); before 0.2.3
// the phase's first point ended the solve kOptimal there.
TEST(RestorationVerdict, AConvergedFirstPhasePointIsNotAnOptimalNonStationaryPoint) {
    int entered = 0;
    for (const double v : {0.1, 0.5})
        for (const double b : {2.0, 5.0, 50.0}) {
            SCOPED_TRACE("v " + std::to_string(v) + " b " + std::to_string(b));
            const auto nlp = std::make_shared<ShiftedSquare>(b, v);
            const hven::IpmResult r = solve(quiet(1.0, 1.0), nlp, Eigen::VectorXd::Zero(1));
            entered += r.counters.restoration_entries > 0;
            EXPECT_FALSE(ended_by_teardown(r)) << r.message;
            if (success(r.status)) {
                EXPECT_LE(nlp->violation(r.x), 1.0) << r.message;
                EXPECT_LE(nlp->stationarity(r.x, r.lambda), 1.0) << r.message << " x " << r.x[0];
            }
        }
    EXPECT_GE(entered, 3) << "vacuous: at least three of these ended falsely before 0.2.3";
}

// The rule itself over tolerances (equal ones of 1 included), both rows, both globalizations, the
// nested presets, the proximal restoration mode and a solve stage: every converged verdict holds
// for the ORIGINAL problem at the returned point.
TEST(RestorationVerdict, EveryConvergedVerdictHoldsForTheOriginalProblem) {
    std::vector<std::pair<std::string, hven::IpmOptions>> configurations;
    configurations.emplace_back("default", hven::IpmOptions{});
    {
        hven::IpmOptions o;
        o.advanced.acceptance_mode = hven::IpmAcceptanceMode::kFunnel;
        configurations.emplace_back("funnel", o);
        o = {};
        o.advanced.restoration_mode = hven::IpmRestorationMode::kProximalSwitch;
        configurations.emplace_back("proximal", o);
        o = {};
        o.phases = {hven::IpmPhase::kSolve, hven::IpmPhase::kOptimize};
        configurations.emplace_back("solve, optimize", o);
    }
    for (const char *preset : {"filter_l1", "soc_recovery_l1", "merit_l1"})
        configurations.emplace_back(preset, hven::ipm_preset(preset));

    int successes = 0, entries = 0;
    for (const auto &[name, options] : configurations)
        for (const auto &[tol_o, tol_f] : std::vector<std::pair<double, double>>{
                 {1e-6, 1e-6}, {1.0, 1.0}, {1.0, 1e-6}, {10.0, 1e-6}, {10.0, 1e-3}})
            for (const bool equality : {false, true})
                for (const double b : {0.0, 2.0, 50.0})
                    for (const double v : {1e-5, 1e-3, 0.1, 0.5})
                        for (const double x0 : {0.0, 0.5})
                            for (const int window : {1, 15}) {
                                hven::IpmOptions o = options;
                                o.common.verbosity = hven::Verbosity::kSilent;
                                o.common.threads = 1;
                                o.common.max_iterations = 200;
                                o.common.optimality_tol = tol_o;
                                o.common.feasibility_tol = tol_f;
                                // The acceptable feasibility test at the convergence one, so one
                                // bound judges both statuses.
                                o.termination.acceptable_equality_tol = tol_f;
                                o.termination.acceptable_inequality_tol = tol_f;
                                o.termination.acceptable_iterations = window;
                                const auto nlp = std::make_shared<ShiftedSquare>(b, v, equality);
                                const auto where = [&](const hven::IpmResult &r) {
                                    return name + ": tolerances " + std::to_string(tol_o) + " " +
                                           std::to_string(tol_f) + (equality ? " =" : " <=") +
                                           " b " + std::to_string(b) + " v " + std::to_string(v) +
                                           " x0 " + std::to_string(x0) + " window " +
                                           std::to_string(window) + ": " + r.message;
                                };
                                const hven::IpmResult r =
                                    solve(o, nlp, Eigen::VectorXd::Constant(1, x0));
                                entries += static_cast<int>(r.counters.restoration_entries);
                                EXPECT_FALSE(ended_by_teardown(r)) << where(r);
                                if (!success(r.status))
                                    continue;
                                ++successes;
                                const double stationarity_bound = std::max(
                                    tol_o, r.status == SolveStatus::kOptimal
                                               ? tol_o
                                               : o.termination.acceptable_stationarity_tol);
                                EXPECT_LE(nlp->violation(r.x), tol_f * (1.0 + 1e-6)) << where(r);
                                EXPECT_LE(nlp->stationarity(r.x, r.lambda),
                                          stationarity_bound * (1.0 + 1e-6))
                                    << where(r);
                            }
    EXPECT_GT(successes, 0) << "vacuous: no solve converged";
    EXPECT_GT(entries, 0) << "vacuous: no solve entered restoration";
}

// "A converged verdict beats a stop" is about the solve's verdict: a stop at the phase's first
// point, converged for the phase only, interrupts the solve and returns the point the phase was
// entered from.
TEST(RestorationVerdict, AStopAtAConvergedFirstPhasePointInterruptsTheSolve) {
    const auto nlp = std::make_shared<ShiftedSquare>(50.0, 0.1);
    const hven::IpmResult r =
        solve(quiet(1.0, 1.0), nlp, Eigen::VectorXd::Zero(1), [](const hven::IterationEvent &e) {
            return e.recovering ? hven::CallbackAction::kStop : hven::CallbackAction::kContinue;
        });
    ASSERT_GE(r.counters.restoration_entries, 1);
    EXPECT_EQ(r.status, SolveStatus::kInterrupted) << r.message;
    EXPECT_TRUE(r.returned_pre_restoration_point);
}

// `return_best` after a restoration return. The return drops its row, so the history is shorter
// than the iteration index; the row reported with the best iterate must still be the best
// iterate's. Every iteration cap is tried, so the exit falls on every iteration of the solve,
// the one that leaves restoration included: the point restoration reached is a candidate for the
// best iterate like every other, so what is returned is the best one and is claimed, and every
// number is its own. Before 0.2.3 the reported row was another iterate's (or past the end of the
// history, an assertion in Debug), and at that cap the claim was made without the point, whose f
// and residuals were the restoration subproblem's.
TEST(RestorationVerdict, AReturnedBestAfterARestorationReturnReportsItsOwnRow) {
    const auto nlp = std::make_shared<WaechterBiegler>();
    const Eigen::Vector3d start(-0.5, 0.1, 0.1);
    int returned_after_a_return = 0, returned_at_a_return = 0;
    for (const char *preset : {"filter_l1", "soc_recovery_l1", "merit_l1"}) {
        SCOPED_TRACE(preset);
        for (hven::Index cap = 1; cap <= 60; ++cap) {
            SCOPED_TRACE(cap);
            hven::IpmOptions o = hven::ipm_preset(preset);
            o.common.verbosity = hven::Verbosity::kSilent;
            o.common.threads = 1;
            o.common.max_iterations = cap;
            o.common.return_best = hven::ReturnBest::kOnLimit;
            int recovering = 0;
            bool resumed = false, last_recovering = false;
            const hven::IpmResult r = solve(o, nlp, start, [&](const hven::IterationEvent &e) {
                last_recovering = e.recovering;
                if (e.recovering)
                    ++recovering;
                else if (recovering > 0)
                    resumed = true;
                return hven::CallbackAction::kContinue;
            });
            if (r.status != SolveStatus::kIterationLimit)
                break; // the cap no longer ends the solve
            ASSERT_TRUE(r.best_iterate.has_value());
            EXPECT_TRUE(r.returned_best_iterate) << r.message;
            EXPECT_EQ((r.x - r.best_iterate->x).lpNorm<Eigen::Infinity>(), 0.0);
            // Equality rows only and unit scales: the row's residual is the point's violation.
            EXPECT_NEAR(r.convergence.feasibility, WaechterBiegler::violation(r.x),
                        1e-12 * std::max(1.0, WaechterBiegler::violation(r.x)));
            EXPECT_NEAR(r.feasibility, WaechterBiegler::violation(r.x), 1e-12);
            EXPECT_EQ(r.f, r.x[0]);
            if (resumed)
                ++returned_after_a_return;
            // The last iteration left restoration: it has no event, and the phase is over.
            if (last_recovering && r.iterations < cap) {
                ++returned_at_a_return;
                // The point restoration reached is the least violated one here; the next iteration
                // would have started from it.
                EXPECT_EQ(r.best_iterate->iteration, cap);
            }
        }
    }
    EXPECT_GT(returned_after_a_return, 0) << "vacuous: no capped solve ran past a return";
    EXPECT_GT(returned_at_a_return, 0) << "vacuous: no cap fell on a return";
}

// A phase that ends at a point within the feasibility tolerance has no evidence of infeasibility.
// Every row's smallest violation is under the tolerance, but the phase reads g + s with s > 0
// (nested) or the sum over the rows (proximal) and refuses the point. The problem has no feasible
// point; within the tolerance the solver cannot tell, and kStalled says so. Twice the tolerance is
// kInfeasible.
TEST(RestorationVerdict, APointWithinTheFeasibilityToleranceIsNoEvidenceOfInfeasibility) {
    const double tol = 1e-6;
    const int copies = 300;
    std::vector<std::pair<std::string, hven::IpmOptions>> configurations;
    configurations.emplace_back("nested", quiet(1.0, tol));
    // The v0.2.0 search: the default one does not end this problem in a proximal phase.
    configurations.emplace_back("proximal", hven::test_support::ipm_v020_search(quiet(1e-6, tol)));
    configurations.back().second.advanced.restoration_mode =
        hven::IpmRestorationMode::kProximalSwitch;
    configurations.back().second.advanced.max_restoration_entries = 1;
    for (auto &[name, o] : configurations) {
        SCOPED_TRACE(name);
        o.termination.acceptable_equality_tol = tol;
        o.termination.acceptable_inequality_tol = tol;
        const Eigen::VectorXd start = Eigen::VectorXd::Zero(1);
        const bool proximal = name == "proximal";
        std::shared_ptr<hven::Nlp> within;
        hven::IpmResult r;
        if (proximal) {
            within = std::make_shared<RepeatedSquare>(copies, 0.5 * tol, true);
            r = solve(o, within, start);
        } else {
            const auto refusing = std::make_shared<RefusesRows>(copies, 0.9999 * tol);
            within = refusing;
            r = solve(entering_restoration(o, tol), refusing, start, refuse_first_search(refusing));
            ASSERT_EQ(refusing->refused, kRefusedTrials) << "PREMISE: one whole line search";
        }
        EXPECT_GE(r.counters.restoration_entries, 1);
        EXPECT_EQ(r.status, SolveStatus::kStalled) << r.message;
        EXPECT_EQ(r.stop_reason, hven::StopReason::kStageStalled);
        EXPECT_NE(r.message.find("meets the constraints and the variable bounds"),
                  std::string::npos)
            << r.message;
        if (!proximal) {
            const auto infeasible = std::make_shared<RefusesRows>(copies, 2.0 * tol);
            const hven::IpmResult above = solve(entering_restoration(o, tol), infeasible, start,
                                                refuse_first_search(infeasible));
            ASSERT_EQ(infeasible->refused, kRefusedTrials) << "PREMISE: one whole line search";
            EXPECT_EQ(above.status, SolveStatus::kInfeasible) << above.message;
            EXPECT_EQ(above.stop_reason, hven::StopReason::kRestorationLocallyInfeasible);
        }

        // The declared variable bounds count too: the program's own bound moves past the point once
        // the solver has recorded its own, so the rows alone are within the tolerance.
        const auto program = hven::detail::make_nlp_program(within);
        hven::IpmSolver solver(o);
        solver.set_iteration_callback([&](const hven::IterationEvent &) {
            program->x_lower_[0] = 0.25;
            return hven::CallbackAction::kContinue;
        });
        const hven::IpmResult outside = solver.solve(hven::detail::problem_ref(*program), start);
        EXPECT_EQ(outside.status, SolveStatus::kInfeasible) << outside.message;
    }
}

// The kStalled exit above under `common.return_best`: the best iterate comes back in place of the
// phase's last point, and each result describes the point it returns.
TEST(RestorationVerdict, AStallAtAFeasiblePointReturnsTheBestIterateWhenAsked) {
    const double tol = 1e-6;
    const RepeatedSquare model(300, 0.9999 * tol);
    double returned[2], violation[2];
    int i = 0;
    for (const auto mode : {hven::ReturnBest::kNever, hven::ReturnBest::kOnAnyNonOptimal}) {
        const bool best = mode == hven::ReturnBest::kOnAnyNonOptimal;
        SCOPED_TRACE(best ? "kOnAnyNonOptimal" : "kNever");
        hven::IpmOptions o = quiet(1.0, tol);
        o.termination.acceptable_equality_tol = tol;
        o.termination.acceptable_inequality_tol = tol;
        o.common.return_best = mode;
        const auto refusing = std::make_shared<RefusesRows>(model.copies, model.v);
        const hven::IpmResult r = solve(entering_restoration(o, tol), refusing,
                                        Eigen::VectorXd::Zero(1), refuse_first_search(refusing));
        ASSERT_EQ(refusing->refused, kRefusedTrials) << "PREMISE: one whole line search";
        ASSERT_GE(r.counters.restoration_entries, 1) << "PREMISE: restoration was entered";
        ASSERT_NE(r.message.find("meets the constraints and the variable bounds"),
                  std::string::npos)
            << "PREMISE: the phase converged at a point within the tolerance; " << r.message;

        EXPECT_EQ(r.status, SolveStatus::kStalled) << r.message;
        EXPECT_EQ(r.stop_reason, hven::StopReason::kStageStalled);
        EXPECT_EQ(r.returned_best_iterate, best);
        EXPECT_EQ(r.message.find("returned the best iterate") != std::string::npos, best)
            << r.message;

        // The point's own values, from the model.
        ASSERT_EQ(r.x.size(), 1);
        ASSERT_EQ(r.lambda.size(), model.copies);
        ASSERT_EQ(r.z.size(), 1);
        const double x = r.x[0], row = x * x + model.v;
        returned[i] = x;
        violation[i] = std::max({0.0, row, -1.0 - x});
        const double stationarity = std::abs(x + 2.0 * x * r.lambda.sum() - r.z[0]);
        const double complementarity = std::max(r.lambda.lpNorm<Eigen::Infinity>() * std::abs(row),
                                                std::abs(r.z[0]) * (x + 1.0));
        // Rounding of a sum over the rows.
        const double eps = 1e-12 * (1.0 + r.lambda.lpNorm<1>() + std::abs(r.z[0]));
        EXPECT_DOUBLE_EQ(r.f, 0.5 * x * x); // the two points' objectives differ
        EXPECT_EQ(r.warm_start.x()[0], x);
        if (best) {
            ASSERT_TRUE(r.best_iterate.has_value());
            EXPECT_EQ(r.best_iterate->x[0], x);
            EXPECT_EQ(r.best_iterate->f, r.f);
            EXPECT_EQ((r.best_iterate->lambda - r.lambda).lpNorm<Eigen::Infinity>(), 0.0);
            EXPECT_EQ(r.best_iterate->z[0], r.z[0]);
            ASSERT_EQ(r.g.size(), model.copies);
            EXPECT_NEAR(r.g.maxCoeff(), row, 1e-15);
            EXPECT_NEAR(r.g.minCoeff(), row, 1e-15);
            EXPECT_NEAR(r.feasibility, violation[i], 1e-15);
            EXPECT_NEAR(r.stationarity, stationarity, eps);
            EXPECT_NEAR(r.complementarity, complementarity, eps);
            EXPECT_NEAR(r.convergence.stationarity, stationarity, eps);
            EXPECT_GE(r.convergence.inequality, violation[i]); // row plus a slack >= 0
        } else {
            // The phase evaluated its own problem there: unmeasured, never another point's value.
            EXPECT_TRUE(std::isnan(r.feasibility)) << r.feasibility;
            EXPECT_TRUE(std::isnan(r.stationarity)) << r.stationarity;
            EXPECT_TRUE(std::isnan(r.complementarity)) << r.complementarity;
        }
        ++i;
    }
    ASSERT_NE(returned[0], returned[1]) << "PREMISE: the best iterate is another point";
    EXPECT_LE(violation[0], tol);
    EXPECT_TRUE(violation[1] <= violation[0] || violation[1] <= tol) << violation[1];
}

} // namespace
