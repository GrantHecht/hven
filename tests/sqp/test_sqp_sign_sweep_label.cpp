// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// A success status of the SQP held against the multipliers it returns. The result's negative
// inequality multipliers are set to zero after the convergence test, which bounds each one's own
// share of the Lagrangian gradient and not their sum.

#include <cmath>
#include <limits>
#include <memory>
#include <string>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/hven.h>

namespace sqp_sign_sweep_test {
namespace {

using hven::SolveStatus;
using hven::SqpOptions;
using hven::SqpResult;
using hven::SqpSolver;
using hven::StopReason;
using hven::Vec;

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kOptimalityTol = 1.0e-6;
constexpr const char *kWhy = "the stationarity exceeds optimality_tol at the returned inequality "
                             "multipliers, whose negative entries were set to zero";

// min 1/2 |x|^2 + c'x  s.t.  J (x_0 + x_k) <= 0 for k = 1..rows. The gradient c is balanced at
// x = 0 by the price -share * kOptimalityTol / J on every row, each inside the dual-sign tolerance;
// no non-negative prices do better there than zero ones, which leave |c_0| = rows * share *
// kOptimalityTol. `pulled` further variables are pulled towards an upper bound of 1e-4, and only
// while x_0 is near zero.
struct SharedColumn final : hven::Nlp {
    static constexpr double kJacobian = 1.0e3;
    static constexpr double kPull = 1.0e-7;
    explicit SharedColumn(int rows, double share = 0.95, int pulled = 0)
        : rows_(rows), pulled_(pulled), price_(share * kOptimalityTol / kJacobian) {}
    int rows_;
    int pulled_;
    double price_;
    mutable int gradients = 0; // asked for so far
    int failing_gradient = -1; // the one that is NaN

    int variables() const { return rows_ + 1 + pulled_; }
    double linear(int i, hven::ConstVecRef x) const {
        if (i > rows_) {
            return std::abs(x[0]) < 1.0e-5 ? -kPull : 0.0;
        }
        return (i == 0 ? rows_ : 1) * kJacobian * price_;
    }
    double curvature(int i) const { return i > rows_ ? 1.0e2 * kPull : 1.0; }

    hven::NlpDimensions dimensions() const override {
        return {variables(), rows_, 2 * rows_, variables()};
    }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl.setConstant(-kInf);
        xu.setConstant(kInf);
        xu.tail(pulled_).setConstant(1.0e-4);
        gl.setConstant(-kInf);
        gu.setZero();
    }
    double eval_f(hven::ConstVecRef x) const override {
        double f = 0.0;
        for (int i = 0; i < variables(); ++i) {
            f += (0.5 * curvature(i) * x[i] + linear(i, x)) * x[i];
        }
        return f;
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        for (int i = 0; i < variables(); ++i) {
            g[i] = curvature(i) * x[i] + linear(i, x);
        }
        if (gradients++ == failing_gradient) {
            g[0] = std::numeric_limits<double>::quiet_NaN();
        }
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        for (int k = 0; k < rows_; ++k) {
            g[k] = kJacobian * (x[0] + x[k + 1]);
        }
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        for (int k = 0; k < rows_; ++k) {
            r[2 * k] = k;
            c[2 * k] = 0;
            r[2 * k + 1] = k;
            c[2 * k + 1] = k + 1;
        }
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override {
        v.setConstant(kJacobian);
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        for (int i = 0; i < variables(); ++i) {
            r[i] = i;
            c[i] = i;
        }
    }
    void eval_hessian(hven::ConstVecRef, double sigma, hven::ConstVecRef,
                      hven::VecRef v) const override {
        for (int i = 0; i < variables(); ++i) {
            v[i] = sigma * curvature(i);
        }
    }

    // ||grad f(x) + J' lambda||_inf over the variables without a bound, from the formulas above.
    double stationarity(const Vec &x, const Vec &lambda) const {
        Vec g(rows_ + 1);
        for (int i = 0; i <= rows_; ++i) {
            g[i] = x[i] + linear(i, x);
        }
        for (int k = 0; k < rows_; ++k) {
            g[0] += kJacobian * lambda[k];
            g[k + 1] += kJacobian * lambda[k];
        }
        return g.lpNorm<Eigen::Infinity>();
    }
};

SqpOptions quiet() {
    SqpOptions o;
    o.common.verbosity = hven::Verbosity::kSilent;
    return o;
}

// The acceptable tier as tight as the convergence test: nothing is acceptable that is not optimal.
SqpOptions no_acceptable_tier() {
    SqpOptions o = quiet();
    o.termination.acceptable_stationarity_tol = o.common.optimality_tol;
    return o;
}

SqpResult solve(const std::shared_ptr<SharedColumn> &model, const SqpOptions &o,
                double start = 1.0) {
    hven::Problem problem(model);
    Vec x0 = Vec::Zero(model->variables());
    x0.head(model->rows_ + 1).setConstant(start);
    return SqpSolver(o).solve(problem, x0);
}

struct Scaling {
    const char *label;
    bool rows;
    hven::SqpColumnScaling columns;
};
constexpr Scaling kUnscaled{"unscaled", false, hven::SqpColumnScaling::kOff};
constexpr Scaling kColumns{"columns", false, hven::SqpColumnScaling::kAlways};
constexpr Scaling kRowsScaled{"rows", true, hven::SqpColumnScaling::kOff};
constexpr Scaling kBoth{"both", true, hven::SqpColumnScaling::kAlways};

void set_scaling(SqpOptions &o, const Scaling &s) {
    o.row_scaling = s.rows;
    o.column_scaling = s.columns;
}

void expect_scaled(const SqpResult &r, const Scaling &s) {
    EXPECT_EQ(r.scaling.active, s.rows) << "premise";
    EXPECT_EQ(r.scaling.columns_active, s.columns != hven::SqpColumnScaling::kOff) << "premise";
}

void expect_the_status_holds_at_the_returned_prices(int rows, const Scaling &s) {
    const auto model = std::make_shared<SharedColumn>(rows);
    const Vec origin = Vec::Zero(rows + 1);
    // PREMISE: at the origin the negative prices balance the gradient, every one of them inside
    // the tolerance in the stationarity's units, and the prices cut to zero do not.
    ASSERT_LE(model->stationarity(origin, Vec::Constant(rows, -model->price_)), 1.0e-15);
    ASSERT_LT(model->price_ * SharedColumn::kJacobian, kOptimalityTol);
    ASSERT_GT(model->stationarity(origin, Vec::Zero(rows)), 1.8 * kOptimalityTol);
    ASSERT_EQ(quiet().common.optimality_tol, kOptimalityTol);
    ASSERT_GT(quiet().termination.acceptable_stationarity_tol, rows * kOptimalityTol);

    for (const bool tier : {true, false}) {
        SCOPED_TRACE(std::string(s.label) + (tier ? "" : ", no acceptable tier"));
        SqpOptions o = tier ? quiet() : no_acceptable_tier();
        set_scaling(o, s);
        const SqpResult r = solve(model, o);
        expect_scaled(r, s);
        ASSERT_EQ(r.x.size(), rows + 1);
        ASSERT_EQ(r.lambda.size(), rows);
        ASSERT_GT(r.counters.diagnostics.ssn.ssn_sign_swept, 0) << "premise: prices were cut";
        if (s.columns == hven::SqpColumnScaling::kOff) { // else measured after the cut
            ASSERT_LE(r.convergence.stationarity, kOptimalityTol) << "premise: it converged";
        }
        const double returned = model->stationarity(r.x, r.lambda);
        ASSERT_GT(returned, kOptimalityTol) << "premise";
        EXPECT_GE(r.lambda.minCoeff(), 0.0);
        EXPECT_NEAR(r.stationarity, returned, 1e-3 * kOptimalityTol);
        EXPECT_EQ(r.status, tier ? SolveStatus::kAcceptable : SolveStatus::kStalled) << r.message;
        EXPECT_EQ(r.stop_reason, StopReason::kNone);
        EXPECT_NE(r.message.find(kWhy), std::string::npos) << r.message;
    }
}

// min x_0 - 3 x_1  s.t.  3 x_0 + 4 x_1 + 2 |x|^2 <= -1.5e-6, x >= 0. No point is feasible; the
// origin is the closest, violating the row by between one and two feasibility tolerances.
struct OnePoint final : hven::Nlp {
    hven::NlpDimensions dimensions() const override { return {2, 1, 2, 2}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        xl.setZero();
        xu.setConstant(kInf);
        gl[0] = -kInf;
        gu[0] = -1.5e-6;
    }
    double eval_f(hven::ConstVecRef x) const override { return x[0] - 3.0 * x[1]; }
    void eval_grad_f(hven::ConstVecRef, hven::VecRef g) const override {
        g[0] = 1.0;
        g[1] = -3.0;
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g[0] = 3.0 * x[0] + 4.0 * x[1] + 2.0 * x.squaredNorm();
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r.setZero();
        c[0] = 0;
        c[1] = 1;
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef v) const override {
        v[0] = 3.0 + 4.0 * x[0];
        v[1] = 4.0 + 4.0 * x[1];
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r[0] = c[0] = 0;
        r[1] = c[1] = 1;
    }
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef lambda,
                      hven::VecRef v) const override {
        v.setConstant(4.0 * lambda[0]);
    }
};

} // namespace

// The multipliers can miss the tolerances with none of them set to zero: a restoration that ends
// without a claim hands back the bound multipliers of the feasibility problem it solved.
TEST(SqpSignSweepLabel, AFailedRestorationIsLabelledAtTheBoundMultipliersItReturns) {
    hven::Problem problem(std::make_shared<OnePoint>());
    SqpOptions options = quiet();
    options.qp_mode = hven::QpMode::kIpqp;
    options.trust_region_initial = 1.0e-9;
    Vec start(2);
    start << 0.0, 0.0;
    const SqpResult r = SqpSolver(options).solve(problem, start);
    ASSERT_EQ(r.counters.diagnostics.ssn.ssn_sign_swept, 0);
    ASSERT_GT(r.stationarity, 1.0);
    EXPECT_EQ(r.status, SolveStatus::kNumericalError) << r.message;
    EXPECT_EQ(r.stop_reason, hven::StopReason::kRestorationNoClaim);
}

TEST(SqpSignSweepLabel, TwoRowsSharingAColumn) {
    expect_the_status_holds_at_the_returned_prices(2, kUnscaled);
    expect_the_status_holds_at_the_returned_prices(2, kColumns);
}

TEST(SqpSignSweepLabel, FiftyRowsSharingAColumn) {
    for (const Scaling &s : {kUnscaled, kColumns}) {
        expect_the_status_holds_at_the_returned_prices(50, s);
    }
}

// With scaled rows the subproblem releases these rows itself, and the solve goes on to the
// solution.
TEST(SqpSignSweepLabel, WithScaledRowsTheSameProblemIsSolved) {
    for (const Scaling &s : {kRowsScaled, kBoth}) {
        SCOPED_TRACE(s.label);
        const auto model = std::make_shared<SharedColumn>(50);
        SqpOptions o = no_acceptable_tier();
        set_scaling(o, s);
        const SqpResult r = solve(model, o);
        expect_scaled(r, s);
        EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
        EXPECT_LE(model->stationarity(r.x, r.lambda), kOptimalityTol);
    }
}

// One row's share is what the convergence test bounds: the cut leaves the point optimal.
TEST(SqpSignSweepLabel, ACutWithinTheToleranceKeepsOptimal) {
    for (const Scaling &s : {kUnscaled, kColumns}) {
        SCOPED_TRACE(s.label);
        const auto model = std::make_shared<SharedColumn>(1);
        SqpOptions o = quiet();
        set_scaling(o, s);
        const SqpResult r = solve(model, o);
        expect_scaled(r, s);
        ASSERT_GT(r.counters.diagnostics.ssn.ssn_sign_swept, 0) << "premise: a price was cut";
        EXPECT_EQ(r.status, SolveStatus::kOptimal) << r.message;
        EXPECT_LE(model->stationarity(r.x, r.lambda), kOptimalityTol);
        EXPECT_EQ(r.message.find(kWhy), std::string::npos) << r.message;
    }
}

// The point is the converged one also where the best iterate is asked for at every failure, and the
// best iterate is attached as at any other stall.
TEST(SqpSignSweepLabel, TheConvergedPointIsReturnedWhateverReturnBestSays) {
    for (const Scaling &s : {kUnscaled, kColumns}) {
        SCOPED_TRACE(s.label);
        const auto model = std::make_shared<SharedColumn>(50);
        SqpOptions o = no_acceptable_tier();
        set_scaling(o, s);
        const SqpResult plain = solve(model, o);
        o.common.return_best = hven::ReturnBest::kOnAnyNonOptimal;
        const SqpResult r = solve(model, o);
        ASSERT_EQ(plain.status, SolveStatus::kStalled) << plain.message;
        EXPECT_EQ(r.status, SolveStatus::kStalled) << r.message;
        EXPECT_FALSE(r.returned_best_iterate);
        EXPECT_EQ(r.x, plain.x);
        EXPECT_EQ(r.lambda, plain.lambda);
        EXPECT_TRUE(r.best_iterate.has_value());
        // An acceptable end is a success and has none.
        o.termination = SqpOptions{}.termination;
        const SqpResult acceptable = solve(model, o);
        ASSERT_EQ(acceptable.status, SolveStatus::kAcceptable) << acceptable.message;
        EXPECT_FALSE(acceptable.best_iterate.has_value());
        EXPECT_FALSE(acceptable.returned_best_iterate);
    }
}

// The label a failed solve gets at an acceptable point is held to the same multipliers. The first
// step ends at the origin with the negative prices, where a tight tolerance refuses their sign; the
// subproblem there, in which more variables reach their bounds, meets the iteration cap. Where the
// cap leaves the walk depends on rounding, and with it the exit: a long step ends the solve at the
// trust-region floor, a short one after further attempts at the same subproblem.
TEST(SqpSignSweepLabel, AnAcceptableLabelHoldsAtTheReturnedPrices) {
    constexpr double kTight = 5e-6;
    constexpr double kLoose = 1e-4;
    const auto model = std::make_shared<SharedColumn>(50, 0.95, 6);
    for (const Scaling &s : {kUnscaled, kColumns}) {
        for (const double tier : {kTight, kLoose}) {
            SCOPED_TRACE(std::string(s.label) + ", tier " + std::to_string(tier));
            SqpOptions o = quiet();
            set_scaling(o, s);
            o.common.optimality_tol = 1e-9;
            o.qp.max_iterations = 3;
            o.advanced.qp_failure_step = false;
            o.trust_region_min = o.trust_region_initial;
            o.termination.acceptable_stationarity_tol = tier;
            const SqpResult r = solve(model, o, 1e-3);
            expect_scaled(r, s);
            // PREMISE: the solve failed, for a reason that can be labelled (a label names it), at a
            // point inside both tiers before the cut and between them after it.
            const auto ended_by = [&r](StopReason reason) {
                return r.stop_reason == reason ||
                       r.message.find(std::string("exit ") + hven::to_string(reason)) !=
                           std::string::npos;
            };
            ASSERT_TRUE(ended_by(StopReason::kTrustRegionFloor) ||
                        ended_by(StopReason::kSubproblemIterationLimit))
                << r.message;
            ASSERT_GT(r.counters.diagnostics.ssn.ssn_sign_swept, 0) << "premise: prices were cut";
            ASSERT_FALSE(r.history.empty());
            ASSERT_LE(r.history.back().stationarity, kTight) << "premise: before the cut";
            ASSERT_LE(r.history.back().stationarity_caller, kTight) << "premise: before the cut";
            const double returned = model->stationarity(r.x, r.lambda);
            ASSERT_GT(returned, 2.0 * kTight) << "premise: after the cut";
            ASSERT_LT(returned, 0.5 * kLoose) << "premise: after the cut";
            if (tier == kLoose) {
                EXPECT_EQ(r.status, SolveStatus::kAcceptable) << r.message;
                EXPECT_EQ(r.stop_reason, StopReason::kNone);
            } else {
                EXPECT_EQ(r.status, SolveStatus::kStalled) << r.message;
                EXPECT_NE(r.stop_reason, StopReason::kNone) << r.message;
            }
        }
    }
}

// Under column scaling the point is measured once more after the status was lowered. Where that
// fails, the status that is a success does not stay, and the stall does.
TEST(SqpSignSweepLabel, ALoweredStatusAndAFailedFinalMeasurement) {
    for (const bool tier : {true, false}) {
        SCOPED_TRACE(tier ? "acceptable" : "stalled");
        SqpOptions o = tier ? quiet() : no_acceptable_tier();
        o.row_scaling = false;
        o.column_scaling = hven::SqpColumnScaling::kAlways;
        const auto clean_model = std::make_shared<SharedColumn>(50);
        const SqpResult clean = solve(clean_model, o);
        ASSERT_EQ(clean.status, tier ? SolveStatus::kAcceptable : SolveStatus::kStalled);
        const auto model = std::make_shared<SharedColumn>(50);
        model->failing_gradient = clean_model->gradients - 1;
        const SqpResult r = solve(model, o);
        EXPECT_EQ(r.x, clean.x);
        EXPECT_EQ(r.lambda, clean.lambda);
        EXPECT_TRUE(std::isnan(r.stationarity));
        EXPECT_EQ(r.evaluation_errors.count, 1);
        EXPECT_EQ(r.status, tier ? SolveStatus::kNumericalError : SolveStatus::kStalled)
            << r.message;
        EXPECT_EQ(r.stop_reason, tier ? StopReason::kNonFiniteIterate : StopReason::kNone);
        EXPECT_NE(r.message.find("final measurement"), std::string::npos) << r.message;
    }
}

} // namespace sqp_sign_sweep_test
