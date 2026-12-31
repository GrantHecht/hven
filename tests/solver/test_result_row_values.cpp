// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// SolveResult::g is the model's own row value at the returned point, on both engines. The engines
// work on g(x) - bound, and the value was formed again by adding the bound: with a bound of 1e10
// it had lost its eighth digit, and with one of 1e19 all of them.

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>
#include <hven/model/problem.h>
#include <hven/sqp/sqp_solver.h>

namespace {

using hven::ConstVecRef;
using hven::Index;
using hven::VecRef;
using Vec = Eigen::VectorXd;

// min x1^2 + x2^2  s.t.  lower <= x1 + x2 <= upper.
struct OneRow final : hven::Nlp {
    double lower, upper;
    mutable std::vector<Vec> row_points; // where the row was asked for

    OneRow(double lo, double hi) : lower(lo), upper(hi) {}
    hven::NlpDimensions dimensions() const override { return {2, 1, 2, 2}; }
    void bounds(VecRef xl, VecRef xu, VecRef gl, VecRef gu) const override {
        xl.setConstant(-hven::kInfinity);
        xu.setConstant(hven::kInfinity);
        gl[0] = lower;
        gu[0] = upper;
    }
    double eval_f(ConstVecRef x) const override { return x.squaredNorm(); }
    void eval_grad_f(ConstVecRef x, VecRef out) const override { out = 2.0 * x; }
    void eval_g(ConstVecRef x, VecRef out) const override {
        row_points.push_back(x);
        out[0] = x[0] + x[1];
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0;
        c << 0, 1;
    }
    void eval_jacobian(ConstVecRef, VecRef out) const override { out.setOnes(); }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_hessian(ConstVecRef, double obj_factor, ConstVecRef, VecRef out) const override {
        out.setConstant(2.0 * obj_factor);
    }
    std::string name() const override { return "OneRow"; }
};

template <class Solver, class Options> void check(double lower, double upper) {
    SCOPED_TRACE(testing::Message() << lower << " <= x1 + x2 <= " << upper);
    Options o;
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    const auto p = std::make_shared<OneRow>(lower, upper);
    hven::Problem problem(p);
    Solver solver(o);
    std::vector<Vec> x, g;
    solver.set_iteration_callback(
        [&](const hven::IterationEvent &e) {
            if (e.g.size() == 1) {
                x.push_back(e.x);
                g.push_back(e.g);
            }
            return hven::CallbackAction::kContinue;
        },
        hven::IterationPayload::kAll);
    const auto r = solver.solve(problem, Vec{{5.0, 1.0}});
    ASSERT_EQ(r.status, hven::SolveStatus::kOptimal) << r.message;
    ASSERT_EQ(r.g.size(), 1);
    EXPECT_EQ(r.g[0], r.x[0] + r.x[1]); // the same expression: equal to the last bit
    ASSERT_FALSE(g.empty());
    EXPECT_EQ(g.back()[0], x.back()[0] + x.back()[1]);
    // The value is the engine's own evaluation at x: the model is not asked again for it.
    EXPECT_EQ(std::count(p->row_points.begin(), p->row_points.end(), r.x), 1);
}

TEST(ResultRowValues, ALargeOtherBoundCostsNoDigit) {
    for (const double upper : {1e3, 1e10, 1e19}) {
        check<hven::IpmSolver, hven::IpmOptions>(1.0, upper);
        check<hven::SqpSolver, hven::SqpOptions>(1.0, upper);
    }
}

TEST(ResultRowValues, ALargeBoundCostsNoDigit) {
    for (const double lower : {-1e3, -1e10, -1e19}) {
        check<hven::IpmSolver, hven::IpmOptions>(lower, hven::kInfinity);
        check<hven::SqpSolver, hven::SqpOptions>(lower, hven::kInfinity);
    }
}

// min 100 (x2 - x1^2)^2 + (1 - x1)^2  s.t.  x1 x2 + x1 <= 1e10, from (-1.2, 1).
struct RosenbrockWithADistantBound final : hven::Nlp {
    static double row(ConstVecRef x) { return x[0] * x[1] + x[0]; }
    static Vec start() { return Vec{{-1.2, 1.0}}; }

    hven::NlpDimensions dimensions() const override { return {2, 1, 2, 3}; }
    void bounds(VecRef xl, VecRef xu, VecRef gl, VecRef gu) const override {
        xl.setConstant(-hven::kInfinity);
        xu.setConstant(hven::kInfinity);
        gl[0] = -hven::kInfinity;
        gu[0] = 1e10;
    }
    double eval_f(ConstVecRef x) const override {
        const double t = x[1] - x[0] * x[0];
        return 100.0 * t * t + (1.0 - x[0]) * (1.0 - x[0]);
    }
    void eval_grad_f(ConstVecRef x, VecRef out) const override {
        const double t = x[1] - x[0] * x[0];
        out << -400.0 * t * x[0] - 2.0 * (1.0 - x[0]), 200.0 * t;
    }
    void eval_g(ConstVecRef x, VecRef out) const override { out[0] = row(x); }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0;
        c << 0, 1;
    }
    void eval_jacobian(ConstVecRef x, VecRef out) const override { out << x[1] + 1.0, x[0]; }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1, 1;
        c << 0, 0, 1;
    }
    void eval_hessian(ConstVecRef x, double obj_factor, ConstVecRef lambda,
                      VecRef out) const override {
        out << obj_factor * (1200.0 * x[0] * x[0] - 400.0 * x[1] + 2.0),
            -400.0 * obj_factor * x[0] + lambda[0], 200.0 * obj_factor;
    }
    std::string name() const override { return "RosenbrockWithADistantBound"; }
};

// The best iterate and the result at one x carry one g, also where the row scaling had the result
// measured again after the best iterate was formed; and one set of diagnostics.
TEST(ResultRowValues, TheBestIteratesValueIsTheResultsAtTheSamePoint) {
    int exact = 0;
    for (const bool scaled : {false, true}) {
        for (int limit = 1; limit <= 13; ++limit) {
            SCOPED_TRACE(testing::Message() << (scaled ? "row scaling, " : "") << limit);
            hven::SqpOptions o;
            o.common.verbosity = hven::Verbosity::kSilent;
            o.common.threads = 1;
            o.common.max_iterations = limit;
            o.common.return_best = hven::ReturnBest::kOnLimit;
            o.row_scaling = scaled;
            hven::Problem problem(std::make_shared<RosenbrockWithADistantBound>());
            const auto r = hven::SqpSolver(o).solve(problem, RosenbrockWithADistantBound::start());
            ASSERT_TRUE(r.returned_best_iterate && r.best_iterate.has_value()) << r.message;
            const hven::IterationSnapshot &best = *r.best_iterate;
            ASSERT_EQ(best.x, r.x);
            EXPECT_EQ(best.g, r.g);
            EXPECT_EQ(best.feasibility, r.feasibility);
            const bool is_exact = best.g[0] == RosenbrockWithADistantBound::row(r.x);
            exact += is_exact;
            if (scaled) {
                EXPECT_TRUE(is_exact) << "the last evaluation of a scaled solve is at the result";
            }
        }
    }
    EXPECT_GT(exact, 13) << "also without scaling";
}

} // namespace
