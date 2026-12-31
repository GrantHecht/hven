// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The result of a solve that ends at a point whose evaluation failed and from which no step can be
// taken back: the start point, and the first iterate of a later phase. It returns that point with
// zero multipliers, and every number beside it is the model's own at that point and for those
// multipliers, or NaN where the model gave none.

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <string>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/core/errors.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>
#include <hven/model/problem.h>
#include <hven/warmstart/ipm_polish_extension.h>

namespace {

using hven::ConstVecRef;
using hven::IpmPhase;
using hven::SolveStatus;
using hven::StopReason;
using hven::VecRef;
using Vec = Eigen::VectorXd;

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();

enum class Fault {
    kNone,
    kObjectiveNaN,
    kGradientNaN,
    kGradientThrows,
    kEqualityNaN,
    kInequalityNaN
};

// min (x1 - 2)^2 + x2^2  s.t.  x1 + x2 = 1,  x1 - 2 x2 <= 4,  -5 <= x1 <= 5, from (-3, 1), where
// the first row is violated by 3 and the second holds.
struct Quadratic final : hven::Nlp {
    Fault fault = Fault::kNone;
    bool only_on_the_first_row = false; // the fault, where x1 + x2 = 1 holds

    bool faulty(Fault f, ConstVecRef x) const {
        return fault == f && (!only_on_the_first_row || std::abs(x[0] + x[1] - 1.0) < 1e-6);
    }

    static Vec start() { return Vec{{-3.0, 1.0}}; }
    static Vec rows(ConstVecRef x) { return Vec{{x[0] + x[1], x[0] - 2.0 * x[1]}}; }
    static Vec gradient(ConstVecRef x) { return Vec{{2.0 * (x[0] - 2.0), 2.0 * x[1]}}; }
    static double violation(ConstVecRef x) {
        const Vec g = rows(x);
        return std::max({std::abs(g[0] - 1.0), g[1] - 4.0, -5.0 - x[0], x[0] - 5.0});
    }

    hven::NlpDimensions dimensions() const override { return {2, 2, 4, 2}; }
    void bounds(VecRef xl, VecRef xu, VecRef gl, VecRef gu) const override {
        xl << -5.0, -kInf;
        xu << 5.0, kInf;
        gl << 1.0, -kInf;
        gu << 1.0, 4.0;
    }
    double eval_f(ConstVecRef x) const override {
        return faulty(Fault::kObjectiveNaN, x) ? kNaN : (x[0] - 2.0) * (x[0] - 2.0) + x[1] * x[1];
    }
    void eval_grad_f(ConstVecRef x, VecRef out) const override {
        if (faulty(Fault::kGradientThrows, x))
            throw hven::EvaluationError("no gradient here");
        out = gradient(x);
        if (faulty(Fault::kGradientNaN, x))
            out[1] = kNaN;
    }
    void eval_g(ConstVecRef x, VecRef out) const override {
        out = rows(x);
        if (faulty(Fault::kEqualityNaN, x))
            out[0] = kNaN;
        if (faulty(Fault::kInequalityNaN, x))
            out[1] = kNaN;
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0, 1, 1;
        c << 0, 1, 0, 1;
    }
    void eval_jacobian(ConstVecRef, VecRef out) const override { out << 1.0, 1.0, 1.0, -2.0; }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_hessian(ConstVecRef, double obj_factor, ConstVecRef, VecRef out) const override {
        out.setConstant(2.0 * obj_factor);
    }
    std::string name() const override { return "Quadratic"; }
};

hven::IpmOptions quiet() {
    hven::IpmOptions o;
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    return o;
}

struct FaultySolve {
    std::shared_ptr<Quadratic> model = std::make_shared<Quadratic>();
    hven::Problem problem{model};
    hven::IpmSolver solver;
    hven::IpmResult result;
    FaultySolve(Fault fault, const hven::IpmOptions &o) : solver(o) {
        model->fault = fault;
        model->only_on_the_first_row = o.phases.size() > 1;
        result = solver.solve(problem, Quadratic::start());
    }
};

// The point is measured although one of its values is not finite: the rows are the model's own (the
// second, which holds, was reported with its slack taken off twice), and so are the residuals that
// do not read the failed value.
void expect_the_models_rows(const hven::IpmResult &r) {
    const double tol = 1e-13;
    EXPECT_TRUE(r.lambda.isZero(0.0));
    EXPECT_TRUE(r.z.isZero(0.0));
    ASSERT_EQ(r.g.size(), 2);
    EXPECT_LE((r.g - Quadratic::rows(r.x)).cwiseAbs().maxCoeff(), tol) << r.g.transpose();
    EXPECT_NEAR(r.feasibility, Quadratic::violation(r.x), tol);
    EXPECT_EQ(r.complementarity, 0.0);
    EXPECT_NEAR(r.convergence.equality, Quadratic::violation(r.x), tol);
    EXPECT_EQ(r.convergence.inequality, 0.0); // the row holds
    EXPECT_NEAR(r.convergence.feasibility, Quadratic::violation(r.x), tol);
    EXPECT_EQ(r.convergence.complementarity, 0.0);
    ASSERT_FALSE(r.history.empty());
    EXPECT_NEAR(r.history.back().feasibility, Quadratic::violation(r.x), tol);
}

TEST(IpmNonFiniteAbort, AStartWithoutAGradientKeepsItsRows) {
    const hven::IpmResult r = FaultySolve(Fault::kGradientNaN, quiet()).result;
    ASSERT_EQ(r.status, SolveStatus::kNumericalError);
    ASSERT_EQ(r.stop_reason, StopReason::kNonFiniteStart);
    ASSERT_GT(Quadratic::violation(r.x), 1.0);
    expect_the_models_rows(r);
    EXPECT_TRUE(std::isnan(r.stationarity));
    EXPECT_TRUE(std::isnan(r.convergence.stationarity));
}

// The gradient was measured, and at zero multipliers it is the stationarity.
TEST(IpmNonFiniteAbort, AStartWithoutAnObjectiveKeepsItsGradientToo) {
    const hven::IpmResult r = FaultySolve(Fault::kObjectiveNaN, quiet()).result;
    ASSERT_EQ(r.status, SolveStatus::kNumericalError);
    ASSERT_EQ(r.stop_reason, StopReason::kNonFiniteStart);
    expect_the_models_rows(r);
    EXPECT_TRUE(std::isnan(r.f));
    const double expected = Quadratic::gradient(r.x).cwiseAbs().maxCoeff();
    EXPECT_NEAR(r.stationarity, expected, 1e-13 * expected);
    EXPECT_NEAR(r.convergence.stationarity, expected, 1e-13 * expected);
}

// A row that is not finite costs the feasibility. The other row and the gradient were measured.
TEST(IpmNonFiniteAbort, AStartWithoutARowKeepsTheRest) {
    for (const Fault fault : {Fault::kEqualityNaN, Fault::kInequalityNaN}) {
        const int failed = fault == Fault::kEqualityNaN ? 0 : 1;
        SCOPED_TRACE(failed == 0 ? "equality" : "inequality");
        const hven::IpmResult r = FaultySolve(fault, quiet()).result;
        ASSERT_EQ(r.status, SolveStatus::kNumericalError);
        ASSERT_EQ(r.stop_reason, StopReason::kNonFiniteStart);
        const double expected = Quadratic::gradient(r.x).cwiseAbs().maxCoeff();
        EXPECT_NEAR(r.stationarity, expected, 1e-13 * expected);
        EXPECT_NEAR(r.convergence.stationarity, expected, 1e-13 * expected);
        EXPECT_EQ(r.complementarity, 0.0);
        EXPECT_TRUE(std::isnan(r.feasibility)) << r.feasibility;
        EXPECT_TRUE(std::isnan(r.convergence.feasibility)) << r.convergence.feasibility;
        ASSERT_EQ(r.g.size(), 2);
        EXPECT_TRUE(std::isnan(r.g[failed])) << r.g[failed];
        EXPECT_NEAR(r.g[1 - failed], Quadratic::rows(r.x)[1 - failed], 1e-13);
    }
}

// The optimality phase starts where the feasibility phase ended, with multipliers that are not zero
// and a gradient that is not finite.
TEST(IpmNonFiniteAbort, ALaterPhaseReportsTheMultipliersItReturns) {
    hven::IpmOptions o = quiet();
    o.phases = {IpmPhase::kSolve, IpmPhase::kOptimize};
    const hven::IpmResult r = FaultySolve(Fault::kGradientNaN, o).result;
    ASSERT_EQ(r.status, SolveStatus::kNumericalError);
    ASSERT_EQ(r.stop_reason, StopReason::kNonFiniteIterate);
    ASSERT_EQ(r.phases.size(), 2u);
    expect_the_models_rows(r);
    EXPECT_TRUE(std::isnan(r.stationarity));
}

// An evaluation that throws gives nothing, so nothing is reported -- and what the solve hands to
// the next one is the point alone: it carried the unmeasured rows, and the next solve refused it.
TEST(IpmNonFiniteAbort, AfterAThrowNothingIsReportedAndTheWarmStartIsUsable) {
    hven::IpmOptions o = quiet();
    o.phases = {IpmPhase::kSolve, IpmPhase::kOptimize};
    FaultySolve run(Fault::kGradientThrows, o);
    const hven::IpmResult &r = run.result;
    ASSERT_EQ(r.status, SolveStatus::kNumericalError);
    ASSERT_EQ(r.stop_reason, StopReason::kNonFiniteIterate);
    for (const double v : {r.f, r.stationarity, r.feasibility, r.complementarity,
                           r.convergence.stationarity, r.convergence.feasibility})
        EXPECT_TRUE(std::isnan(v)) << v;
    EXPECT_TRUE(r.g.array().isNaN().all()) << r.g.transpose();
    ASSERT_FALSE(r.history.empty());
    EXPECT_TRUE(std::isnan(r.history.back().feasibility));

    ASSERT_FALSE(r.warm_start.empty());
    EXPECT_EQ(hven::find_ipm_polish(r.warm_start), nullptr);
    run.model->fault = Fault::kNone;
    hven::IpmResult next;
    ASSERT_NO_THROW(next = run.solver.solve(run.problem, r.x, r.warm_start));
    EXPECT_EQ(next.status, SolveStatus::kOptimal) << next.message;
}

} // namespace
