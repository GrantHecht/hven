// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// The point a restoration is entered from is a candidate for the best iterate.
//
// It is an iterate of the original problem like any other, but the tracker is suspended from the
// entry on, and its own iteration ends after the entry: it was never compared, at any iteration,
// and return_best could return a worse iterate than one the solve had already stood on. It is
// offered before the entry, with the residuals and the multipliers the original problem has there.
//
// Violations, objectives and stationarity are computed here from the model's own formulas at the
// points the callback reports; the entry's row in the history is not read.

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/core/errors.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>
#include <hven/model/problem.h>

namespace {

using hven::ConstVecRef;
using hven::Index;
using hven::IpmRestorationMode;
using hven::ReturnBest;
using hven::SolveStatus;
using hven::VecRef;
using Vec = Eigen::VectorXd;
using Mat = Eigen::MatrixXd;

constexpr double kInf = std::numeric_limits<double>::infinity();

enum class Callback { kF, kGradient };
enum class Failure { kThrow, kNaN, kRuntimeError };

// f = offset + sum(q x^2 / 2 + c x), rows a x + d x^2 = b, and a box. f and its gradient fail
// where `fails` says so; `asked` is how often that callback was asked for this x, this call too.
struct QuadraticNlp : hven::Nlp {
    double offset = 0.0;
    Vec q, c, b, x0, xl, xu;
    Mat a, d;

    std::function<bool(Callback, ConstVecRef, int asked)> fails;
    Failure how = Failure::kThrow;
    mutable std::vector<Vec> f_points, gradient_points;

    Index n() const { return x0.size(); }
    Index m() const { return b.size(); }

    double f(ConstVecRef x) const {
        return offset + (0.5 * q.array() * x.array().square() + c.array() * x.array()).sum();
    }
    Vec gradient(ConstVecRef x) const { return q.cwiseProduct(x) + c; }
    Vec rows(ConstVecRef x) const { return a * x + d * Vec(x.array().square()); }
    Mat jacobian(ConstVecRef x) const { return a + 2.0 * d * x.asDiagonal(); }
    double violation(ConstVecRef x) const {
        return std::max(
            {0.0, (rows(x) - b).cwiseAbs().maxCoeff(), (xl - x).maxCoeff(), (x - xu).maxCoeff()});
    }
    double stationarity(ConstVecRef x, ConstVecRef lambda) const {
        return (gradient(x) + jacobian(x).transpose() * lambda).cwiseAbs().maxCoeff();
    }

    static int count(const std::vector<Vec> &points, ConstVecRef x) {
        return static_cast<int>(
            std::count_if(points.begin(), points.end(), [&](const Vec &p) { return p == x; }));
    }
    bool fail(Callback which, std::vector<Vec> &points, ConstVecRef x) const {
        points.push_back(x);
        if (!fails || !fails(which, x, count(points, x)))
            return false;
        if (how == Failure::kThrow)
            throw hven::EvaluationError("the model cannot be evaluated here");
        if (how == Failure::kRuntimeError)
            throw std::runtime_error("the model broke");
        return true;
    }

    hven::NlpDimensions dimensions() const override {
        return {n(), m(), n() * m(), n() * (n() + 1) / 2};
    }
    void bounds(VecRef lo, VecRef hi, VecRef row_lo, VecRef row_hi) const override {
        lo = xl;
        hi = xu;
        row_lo = b;
        row_hi = b;
    }
    double eval_f(ConstVecRef x) const override {
        return fail(Callback::kF, f_points, x) ? std::numeric_limits<double>::quiet_NaN() : f(x);
    }
    void eval_grad_f(ConstVecRef x, VecRef out) const override {
        const bool bad = fail(Callback::kGradient, gradient_points, x);
        out = gradient(x);
        if (bad)
            out[0] = std::numeric_limits<double>::quiet_NaN();
    }
    void eval_g(ConstVecRef x, VecRef out) const override { out = rows(x); }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef col) const override {
        for (Index i = 0, k = 0; i < m(); ++i)
            for (Index j = 0; j < n(); ++j, ++k) {
                r[k] = i;
                col[k] = j;
            }
    }
    void eval_jacobian(ConstVecRef x, VecRef out) const override {
        const Mat full = jacobian(x);
        for (Index i = 0, k = 0; i < m(); ++i)
            for (Index j = 0; j < n(); ++j, ++k)
                out[k] = full(i, j);
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef col) const override {
        for (Index i = 0, k = 0; i < n(); ++i)
            for (Index j = 0; j <= i; ++j, ++k) {
                r[k] = i;
                col[k] = j;
            }
    }
    void eval_hessian(ConstVecRef, double obj_factor, ConstVecRef lambda,
                      VecRef out) const override {
        const Vec diagonal = obj_factor * q + 2.0 * d.transpose() * lambda;
        for (Index i = 0, k = 0; i < n(); ++i)
            for (Index j = 0; j <= i; ++j, ++k)
                out[k] = i == j ? diagonal[i] : 0.0;
    }
    std::string name() const override { return "QuadraticNlp"; }
};

using ProblemPtr = std::shared_ptr<QuadraticNlp>;

// Two variables in a box, two equalities. The second iterate violates by 0.783, the start by 1.559,
// and restoration is entered from the second.
ProblemPtr entering_problem() {
    auto p = std::make_shared<QuadraticNlp>();
    p->offset = 3.0;
    p->q = Vec{{1.4, 1.0}};
    p->c = Vec{{-0.6, 0.5}};
    p->a = Mat{{0.1, -0.2}, {-0.4, -0.6}};
    p->d = Mat{{0.7, 0.5}, {0.5, -0.3}};
    p->b = Vec{{-0.8, -0.6}};
    p->x0 = Vec{{-2.3, 0.8}};
    p->xl = Vec{{-1.0, -0.6}};
    p->xu = Vec{{1.4, 2.5}};
    return p;
}

hven::IpmOptions options(IpmRestorationMode mode, int limit, ReturnBest return_best) {
    hven::IpmOptions o;
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.common.max_iterations = limit;
    o.common.return_best = return_best;
    o.advanced.restoration_mode = mode;
    return o;
}

// The first restoration's entry, from the callback: the iterates before it, the last of them the
// one it is entered from, and the first iteration inside it.
struct Entry {
    int inside = 0;
    Vec x;
    double violation = 0.0;
    double best_before = kInf;
};

Entry find_entry(IpmRestorationMode mode) {
    const ProblemPtr p = entering_problem();
    std::vector<Vec> iterates;
    Entry entry;
    hven::IpmSolver solver(options(mode, 60, ReturnBest::kNever));
    solver.set_iteration_callback([&](const hven::IterationEvent &e) {
        if (!e.recovering) {
            iterates.push_back(e.x);
            return hven::CallbackAction::kContinue;
        }
        entry.inside = static_cast<int>(e.iteration);
        return hven::CallbackAction::kStop;
    });
    hven::Problem problem(p);
    solver.solve(problem, p->x0);
    if (entry.inside == 0 || iterates.size() < 2)
        return {};
    entry.x = iterates.back();
    entry.violation = p->violation(entry.x);
    iterates.pop_back();
    for (const Vec &x : iterates)
        entry.best_before = std::min(entry.best_before, p->violation(x));
    return entry;
}

// Every field is the entry point's, in the original problem's measure.
void expect_entry_point(const QuadraticNlp &p, const hven::IpmResult &r, const Entry &entry) {
    EXPECT_TRUE(r.returned_best_iterate);
    EXPECT_NE(r.message.find("returned the best iterate"), std::string::npos) << r.message;
    EXPECT_EQ(r.x, entry.x);
    ASSERT_TRUE(r.best_iterate.has_value());
    EXPECT_EQ(r.best_iterate->x, r.x);
    EXPECT_EQ(r.best_iterate->lambda, r.lambda);
    EXPECT_FALSE(r.best_iterate->recovering);
    EXPECT_NEAR(r.f, p.f(r.x), 1e-11);
    EXPECT_NEAR(r.feasibility, entry.violation, 1e-10);
    EXPECT_NEAR(r.convergence.equality, entry.violation, 1e-10);
    EXPECT_NEAR(r.convergence.feasibility, entry.violation, 1e-10);
    EXPECT_NEAR(r.best_iterate->feasibility, entry.violation, 1e-10);
    // The multipliers from before the entry, which starts its own at zero.
    EXPECT_GT(r.lambda.cwiseAbs().maxCoeff(), 1.0);
    const Vec residual = p.gradient(r.x) + p.jacobian(r.x).transpose() * r.lambda - r.z;
    const double stationarity = residual.cwiseAbs().maxCoeff();
    EXPECT_NEAR(r.stationarity, stationarity, 1e-9 * (1.0 + stationarity));
    EXPECT_NEAR(r.convergence.stationarity, stationarity, 1e-9 * (1.0 + stationarity));
}

class IpmEntryPointCandidate : public testing::TestWithParam<IpmRestorationMode> {};

TEST_P(IpmEntryPointCandidate, ALimitInsideTheRestorationReturnsTheBetterEntryPoint) {
    const Entry entry = find_entry(GetParam());
    ASSERT_GT(entry.inside, 0);
    // The premise: the entry point is better than every iterate before it.
    ASSERT_LT(entry.violation, 0.6 * entry.best_before);
    // The limit on the entry's own iteration, and one iteration into the restoration.
    for (int limit = entry.inside; limit <= entry.inside + 1; ++limit) {
        SCOPED_TRACE(limit);
        const ProblemPtr off = entering_problem(), on = entering_problem();
        hven::Problem problem_off(off), problem_on(on);
        const hven::IpmResult last = hven::IpmSolver(options(GetParam(), limit, ReturnBest::kNever))
                                         .solve(problem_off, off->x0);
        const hven::IpmResult best =
            hven::IpmSolver(options(GetParam(), limit, ReturnBest::kOnLimit))
                .solve(problem_on, on->x0);
        EXPECT_EQ(last.status, SolveStatus::kIterationLimit);
        EXPECT_EQ(best.status, SolveStatus::kIterationLimit);
        expect_entry_point(*on, best, entry);
        // The offer asks the model nothing.
        EXPECT_EQ(on->f_points.size(), off->f_points.size());
        EXPECT_EQ(on->gradient_points.size(), off->gradient_points.size());
        EXPECT_EQ(best.iterations, last.iterations);
    }
}

TEST_P(IpmEntryPointCandidate, ACallbackThatStopsForTheBestInsideTheRestorationGetsIt) {
    const Entry entry = find_entry(GetParam());
    ASSERT_GT(entry.inside, 0);
    const ProblemPtr p = entering_problem();
    hven::IpmSolver solver(options(GetParam(), 60, ReturnBest::kNever));
    solver.set_iteration_callback([](const hven::IterationEvent &e) {
        return e.recovering ? hven::CallbackAction::kStopReturnBest
                            : hven::CallbackAction::kContinue;
    });
    hven::Problem problem(p);
    const hven::IpmResult r = solver.solve(problem, p->x0);
    EXPECT_EQ(r.status, SolveStatus::kInterrupted);
    expect_entry_point(*p, r, entry);
}

INSTANTIATE_TEST_SUITE_P(Modes, IpmEntryPointCandidate,
                         testing::Values(IpmRestorationMode::kL1Nested,
                                         IpmRestorationMode::kProximalSwitch));

} // namespace
