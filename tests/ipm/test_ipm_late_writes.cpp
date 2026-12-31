// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// What a result says about its returned point, held against the model's own callbacks at that
// point: the kAcceptable label of a substituted best iterate, the exits that substitute none, and
// the measured fields of a solve that ended where the model could not be evaluated.

#include <cmath>
#include <limits>
#include <memory>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/hven.h>

namespace late_writes_test {
namespace {

using hven::IpmOptions;
using hven::IpmResult;
using hven::IpmSolver;
using hven::ReturnBest;
using hven::SolveStatus;
using hven::Vec;

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

// min k (exp(x) - 20 x): smooth, strictly convex, no rows, no bounds; the minimizer is ln 20.
struct SteepExponential final : hven::Nlp {
    static constexpr double kScale = 1.0e9;
    static double derivative(double x) { return kScale * (std::exp(x) - 20.0); }

    hven::NlpDimensions dimensions() const override { return {1, 0, 0, 1}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef, hven::VecRef) const override {
        xl[0] = -kInf;
        xu[0] = kInf;
    }
    double eval_f(hven::ConstVecRef x) const override {
        return kScale * (std::exp(x[0]) - 20.0 * x[0]);
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g[0] = derivative(x[0]);
    }
    void eval_g(hven::ConstVecRef, hven::VecRef) const override {}
    void jacobian_structure(hven::IndexVecRef, hven::IndexVecRef) const override {}
    void eval_jacobian(hven::ConstVecRef, hven::VecRef) const override {}
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r[0] = 0;
        c[0] = 0;
    }
    void eval_hessian(hven::ConstVecRef x, double sigma, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v[0] = sigma * kScale * std::exp(x[0]);
    }
};

// min z + y^p  s.t.  z = 1, for p = 2 or 4; the solution is (0, 1) with objective 1. A start below
// the row by less than the feasibility tolerance ties with it on violation and can undercut it on
// the objective, so the walk's first point stays its best one.
struct PowerOnARow final : hven::Nlp {
    static constexpr double kRowViolation = 5.0e-7;
    explicit PowerOnARow(int power) : power_(power) {}
    int power_;

    double objective(const Vec &x) const { return x[1] + std::pow(x[0], power_); }
    // The stationarity at the best multiplier of the row, -1: the derivative in y.
    double stationarity(const Vec &x) const {
        return std::abs(power_ * std::pow(x[0], power_ - 1));
    }

    hven::NlpDimensions dimensions() const override { return {2, 1, 1, 1}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl.setConstant(-kInf);
        xu.setConstant(kInf);
        gl[0] = 1.0;
        gu[0] = 1.0;
    }
    double eval_f(hven::ConstVecRef x) const override { return objective(x); }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g[0] = power_ * std::pow(x[0], power_ - 1);
        g[1] = 1.0;
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g[0] = x[1]; }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r[0] = 0;
        c[0] = 1;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override { v[0] = 1.0; }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r[0] = 0;
        c[0] = 0;
    }
    void eval_hessian(hven::ConstVecRef x, double sigma, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v[0] = sigma * power_ * (power_ - 1) * std::pow(x[0], power_ - 2);
    }
};

// min 1e5 (exp(y) - 2 y)  s.t.  z = 1, from y = 1 and z off the row by 5e-5. The model answers at
// the start point only: everywhere else its objective gradient throws, or is NaN.
struct GradientOnlyAtStart final : hven::Nlp {
    static constexpr double kRowViolation = 5.0e-5;
    static constexpr double kScale = 1.0e5;
    static double objective(double y) { return kScale * (std::exp(y) - 2.0 * y); }
    static double derivative(double y) { return kScale * (std::exp(y) - 2.0); }
    explicit GradientOnlyAtStart(bool throws) : throws_(throws) {}
    static Vec start() { return Vec{{1.0, 1.0 + kRowViolation}}; }
    bool throws_;
    mutable int failures_ = 0;

    hven::NlpDimensions dimensions() const override { return {2, 1, 1, 1}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl.setConstant(-kInf);
        xu.setConstant(kInf);
        gl[0] = 1.0;
        gu[0] = 1.0;
    }
    double eval_f(hven::ConstVecRef x) const override { return objective(x[0]); }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g[0] = derivative(x[0]);
        g[1] = 0.0;
        if (x[0] == start()[0] && x[1] == start()[1])
            return;
        ++failures_;
        if (throws_)
            throw hven::EvaluationError("the gradient is available at the start point only");
        g[0] = kNaN;
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override { g[0] = x[1]; }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r[0] = 0;
        c[0] = 1;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override { v[0] = 1.0; }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r[0] = 0;
        c[0] = 0;
    }
    void eval_hessian(hven::ConstVecRef x, double sigma, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v[0] = sigma * kScale * std::exp(x[0]);
    }
};

IpmOptions quiet() {
    IpmOptions o;
    o.common.verbosity = hven::Verbosity::kSilent;
    return o;
}

// The acceptable tier's default stationarity tolerance.
constexpr double kAcceptableStationarity = 1.0e-4;

} // namespace

// A kAcceptable label describes the RETURNED point: with return_best the best iterate replaces the
// one the acceptable test read, so the replacement has to meet the tier too.
TEST(IpmLateWrites, AnAcceptableResultsPointMeetsTheAcceptableTolerances) {
    const auto model = std::make_shared<SteepExponential>();
    const Vec x0 = Vec::Constant(1, 2.0);

    hven::Problem problem(model);
    // PREMISE: without the substitution the solve ends kAcceptable at a point that meets the tier.
    IpmOptions last = quiet();
    ASSERT_EQ(last.termination.acceptable_stationarity_tol, kAcceptableStationarity);
    const IpmResult control = IpmSolver(last).solve(problem, x0);
    ASSERT_EQ(control.status, SolveStatus::kAcceptable) << control.message;
    ASSERT_LE(std::abs(SteepExponential::derivative(control.x[0])), kAcceptableStationarity);

    IpmOptions best = quiet();
    best.common.return_best = ReturnBest::kOnAnyNonOptimal;
    const IpmResult r = IpmSolver(best).solve(problem, x0);
    // The same walk: tracking a best iterate never moves it.
    ASSERT_EQ(r.iterations, control.iterations);
    if (r.status == SolveStatus::kAcceptable || r.status == SolveStatus::kOptimal) {
        EXPECT_LE(std::abs(SteepExponential::derivative(r.x[0])), kAcceptableStationarity)
            << "status " << to_string(r.status) << ", x " << r.x[0] << ", returned_best_iterate "
            << r.returned_best_iterate << ", message: " << r.message;
    }
}

// The other side of that rule: a best iterate that meets the tier is still handed back, on its own
// single reading, whatever the consecutive-iterate window asked of the walk.
TEST(IpmLateWrites, AnAcceptableBestIterateIsStillReturned) {
    const auto model = std::make_shared<PowerOnARow>(4);
    hven::Problem problem(model);
    const Vec x0{{2.0e-2, 1.0 - PowerOnARow::kRowViolation}};

    // PREMISE: the start meets the acceptable tier and not the optimal one, and the solve without
    // the substitution ends kAcceptable at another point, whose objective is higher.
    IpmOptions last = quiet();
    last.termination.acceptable_iterations = 1;
    ASSERT_LE(model->stationarity(x0), kAcceptableStationarity);
    ASSERT_GT(model->stationarity(x0), last.common.optimality_tol);
    ASSERT_LT(PowerOnARow::kRowViolation, last.common.feasibility_tol);
    const IpmResult control = IpmSolver(last).solve(problem, x0);
    ASSERT_EQ(control.status, SolveStatus::kAcceptable) << control.message;
    ASSERT_NE(control.x, x0);
    ASSERT_LT(model->objective(x0), model->objective(control.x));

    IpmOptions best = last;
    best.common.return_best = ReturnBest::kOnAnyNonOptimal;
    const IpmResult r = IpmSolver(best).solve(problem, x0);
    EXPECT_EQ(r.status, SolveStatus::kAcceptable) << r.message;
    EXPECT_TRUE(r.returned_best_iterate) << r.message;
    EXPECT_EQ(r.x, x0);
    EXPECT_LE(model->stationarity(r.x), kAcceptableStationarity);
}

// A kOptimal exit returns the point it converged at, even where an earlier point is the better one
// by the best-iterate order.
TEST(IpmLateWrites, AnOptimalExitNeverReturnsAnEarlierPoint) {
    const auto model = std::make_shared<PowerOnARow>(2);
    hven::Problem problem(model);
    const Vec x0{{3.0e-4, 1.0 - PowerOnARow::kRowViolation}};

    IpmOptions options = quiet();
    options.common.return_best = ReturnBest::kOnAnyNonOptimal;
    ASSERT_LT(PowerOnARow::kRowViolation, options.common.feasibility_tol);
    ASSERT_GT(model->stationarity(x0), options.common.optimality_tol);

    const IpmResult r = IpmSolver(options).solve(problem, x0);
    ASSERT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    // PREMISE: the start is the better point (violation tied, objective lower), and the tracker
    // holds it: the same walk cut short by a limit hands it back.
    ASSERT_LT(model->objective(x0), model->objective(r.x));
    ASSERT_GT(r.iterations, 1);
    IpmOptions cut = options;
    cut.common.max_iterations = r.iterations - 1;
    const IpmResult limited = IpmSolver(cut).solve(problem, x0);
    ASSERT_EQ(limited.status, SolveStatus::kIterationLimit) << limited.message;
    ASSERT_TRUE(limited.returned_best_iterate);
    ASSERT_EQ(limited.x, x0);

    EXPECT_FALSE(r.returned_best_iterate) << r.message;
    EXPECT_NE(r.x, x0);
    EXPECT_LE(model->stationarity(r.x), options.common.optimality_tol);
    EXPECT_LE(std::abs(r.x[1] - 1.0), options.common.feasibility_tol);
}

namespace {

// Every field the result fills at a point where the model gave no gradient is either NaN or empty
// (unmeasured), or agrees with the model.
void expect_fields_true_or_unmeasured(bool throws) {
    const auto model = std::make_shared<GradientOnlyAtStart>(throws);
    hven::Problem problem(model);
    const IpmResult r = IpmSolver(quiet()).solve(problem, GradientOnlyAtStart::start());

    // PREMISE: the solve took a step, ended on the failed evaluation, and stands off the row.
    ASSERT_EQ(r.status, SolveStatus::kNumericalError) << r.message;
    ASSERT_EQ(r.stop_reason, hven::StopReason::kNonFiniteIterate) << r.message;
    ASSERT_GT(model->failures_, 0);
    ASSERT_GT(r.counters.nonfinite_step_rollbacks, 0);
    ASSERT_NE(r.x, GradientOnlyAtStart::start());
    ASSERT_FALSE(r.returned_best_iterate);
    const double violation = std::abs(r.x[1] - 1.0);
    ASSERT_GT(violation, 1.0e-5);
    const double f = GradientOnlyAtStart::objective(r.x[0]);
    ASSERT_GT(f, 7.0e4);

    EXPECT_TRUE(std::isnan(r.f) || std::abs(r.f - f) <= 1.0e-12 * f)
        << "f " << r.f << ", true " << f;
    // The multipliers are cleared, so the declared stationarity is the objective gradient's norm.
    const double stationarity = std::abs(GradientOnlyAtStart::derivative(r.x[0]));
    ASSERT_GT(stationarity, 7.0e4);
    EXPECT_TRUE(std::isnan(r.stationarity) ||
                std::abs(r.stationarity - stationarity) <= 1.0e-12 * stationarity)
        << "stationarity " << r.stationarity << ", true " << stationarity;
    EXPECT_TRUE(std::isnan(r.feasibility) || std::abs(r.feasibility - violation) < 1.0e-12)
        << "feasibility " << r.feasibility << ", true " << violation;
    EXPECT_TRUE(r.g.size() == 0 || std::isnan(r.g[0]) || std::abs(r.g[0] - r.x[1]) < 1.0e-12)
        << "g " << r.g[0] << ", true " << r.x[1];
    EXPECT_TRUE(std::isnan(r.convergence.feasibility) ||
                std::abs(r.convergence.feasibility - violation) < 1.0e-9)
        << "convergence.feasibility " << r.convergence.feasibility << ", true " << violation;
}

} // namespace

TEST(IpmLateWrites, AThrowingModelsLastPointReportsNothingItDidNotMeasure) {
    expect_fields_true_or_unmeasured(/*throws=*/true);
}

TEST(IpmLateWrites, ANaNModelsLastPointReportsNothingItDidNotMeasure) {
    expect_fields_true_or_unmeasured(/*throws=*/false);
}

} // namespace late_writes_test
