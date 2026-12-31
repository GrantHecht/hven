// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// THE RELATIVE TEST OF AN OPTIMAL POINT (sqp.relative_optimality_test; detail::OptimalityLimits):
// optimality_tol times the largest multiplier, below two fixed ceilings, and never for feasibility.

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/detail/sqp/sqp_solver_impl.h>
#include <hven/detail/warmstart/sqp_warm_access.h>
#include <hven/experimental/options.h>
#include <hven/hven.h>

using namespace hven;

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kTol = 1e-6;

TEST(RelativeOptimalityLimits, GrowWithTheLargestPriceUpToTheCeilings) {
    const auto at = [](double price) { return detail::relative_optimality_limits(kTol, price); };
    for (const double price : {0.0, 0.5, 1.0}) {
        EXPECT_EQ(at(price).stationarity, kTol) << price;
        EXPECT_EQ(at(price).complementarity, kTol) << price;
    }
    EXPECT_DOUBLE_EQ(at(50.0).stationarity, 5e-5);
    EXPECT_DOUBLE_EQ(at(50.0).complementarity, 5e-5);
    EXPECT_DOUBLE_EQ(at(1e4).stationarity, 1e-2);
    EXPECT_EQ(at(1e4).complementarity, 1e-4);
    for (const double price : {1e9, 1e43, std::numeric_limits<double>::max()}) {
        EXPECT_EQ(at(price).stationarity, 1.0) << price;
        EXPECT_EQ(at(price).complementarity, 1e-4) << price;
    }
    for (const double price : {kInf, std::numeric_limits<double>::quiet_NaN()}) {
        EXPECT_EQ(at(price).stationarity, kTol) << price;
        EXPECT_EQ(at(price).complementarity, kTol) << price;
    }
    // A tolerance above a ceiling is the caller's own.
    EXPECT_EQ(detail::relative_optimality_limits(1e-2, 1e9).complementarity, 1e-2);
    EXPECT_EQ(detail::relative_optimality_limits(2.0, 1e9).stationarity, 2.0);
}

/// weight (e^x - x) + price u with u >= 0: the least is at 0, where the bound of u has the
/// multiplier `price`. Newton's step from x > 1 is about 1, so the slope falls slowly at first.
struct Exponential final : Nlp {
    double weight, price;
    Exponential(double w, double p) : weight(w), price(p) {}
    NlpDimensions dimensions() const override { return {2, 0, 0, 1}; }
    void bounds(VecRef xl, VecRef xu, VecRef, VecRef) const override {
        xl << -kInf, 0.0;
        xu.setConstant(kInf);
    }
    double eval_f(ConstVecRef x) const override {
        return weight * (std::exp(x[0]) - x[0]) + price * x[1];
    }
    void eval_grad_f(ConstVecRef x, VecRef g) const override {
        g << weight * (std::exp(x[0]) - 1.0), price;
    }
    void eval_g(ConstVecRef, VecRef) const override {}
    void jacobian_structure(IndexVecRef, IndexVecRef) const override {}
    void eval_jacobian(ConstVecRef, VecRef) const override {}
    void hessian_structure(IndexVecRef r, IndexVecRef c) const override {
        r[0] = 0;
        c[0] = 0;
    }
    void eval_hessian(ConstVecRef x, double sigma, ConstVecRef, VecRef v) const override {
        v[0] = sigma * weight * std::exp(x[0]);
    }
};

struct Descent {
    SqpResult r;
    std::vector<double> slopes; // of every major, by the formula
};

Descent run(double weight, double price, bool relative, bool kernel,
            const Vec &start = Vec{{3.0, 0.0}}) {
    const auto model = std::make_shared<Exponential>(weight, price);
    SqpOptions o;
    o.common.verbosity = Verbosity::kSilent;
    o.trust_region_initial = 100.0;
    o.experimental.set<experimental::SqpRelativeOptimalityTest>(relative);
    SqpSolver s(o);
    Descent out;
    s.set_iteration_callback([&](const IterationEvent &e) {
        out.slopes.push_back(std::abs(weight * (std::exp(e.x[0]) - 1.0)));
        return CallbackAction::kContinue;
    });
    detail::SqpSolverAccess::impl(s).use_active_set_kernel(kernel);
    Problem problem(model);
    out.r = s.solve(problem, start);
    return out;
}

bool says(const SqpResult &r, const char *words) {
    return r.message.find(words) != std::string::npos;
}

class RelativeOptimality : public ::testing::TestWithParam<bool> {};
INSTANTIATE_TEST_SUITE_P(Engines, RelativeOptimality, ::testing::Bool(),
                         [](const auto &i) { return i.param ? "Kernel" : "Walk"; });

// The sizes of the slope on the way down from 3: 19, 6.0, 1.6, 0.3, 0.02, 1e-4, 4e-9 times weight.
TEST_P(RelativeOptimality, ALargeMultiplierEndsTheSolveEarlier) {
    const Descent absolute = run(1.0, 1e3, false, GetParam());
    const Descent relative = run(1.0, 1e3, true, GetParam());
    ASSERT_EQ(absolute.r.status, SolveStatus::kOptimal) << absolute.r.message;
    ASSERT_EQ(relative.r.status, SolveStatus::kOptimal) << relative.r.message;
    EXPECT_LE(absolute.r.stationarity, kTol);
    EXPECT_GT(relative.r.stationarity, kTol);
    EXPECT_LE(relative.r.stationarity, 1e3 * kTol);
    // The residual is reported as it is, and the message says by what the point passed.
    EXPECT_NEAR(relative.r.stationarity, std::abs(std::exp(relative.r.x(0)) - 1.0), 1e-9);
    EXPECT_TRUE(says(relative.r, "relative to the largest multiplier, 1e+03"))
        << relative.r.message;
    EXPECT_FALSE(says(absolute.r, "relative to")) << absolute.r.message;
}

TEST_P(RelativeOptimality, WithoutALargeMultiplierItIsTheAbsoluteTest) {
    const Descent absolute = run(1.0, 0.5, false, GetParam());
    const Descent relative = run(1.0, 0.5, true, GetParam());
    EXPECT_EQ(relative.r.x, absolute.r.x);
    EXPECT_EQ(relative.r.message, absolute.r.message);
    EXPECT_EQ(relative.slopes.size(), absolute.slopes.size());
}

TEST_P(RelativeOptimality, NoMultiplierExcusesASlopeAboveOne) {
    // 1e9 times the tolerance is 1e3: the slopes of 19, 6.0 and 1.6 on the way are all below that.
    const Descent relative = run(1.0, 1e9, true, GetParam());
    ASSERT_EQ(relative.r.status, SolveStatus::kOptimal) << relative.r.message;
    EXPECT_GT(relative.slopes.front(), 10.0) << "premise";
    EXPECT_LE(relative.r.stationarity, 1.0);
    EXPECT_GT(relative.r.stationarity, 1e-3) << "premise: the ceiling decided";
}

/// e^x - x + cost u with the row kJacobian u. The multiplier 1e3 is the row's (row >= 0, u free) or
/// the bound's of u (u >= 0, row <= 1e6); at the solution x = u = 0.
struct PricedRowOrBound final : Nlp {
    static constexpr double kJacobian = 1e4, kPrice = 1e3;
    bool on_row;
    explicit PricedRowOrBound(bool row) : on_row(row) {}
    double cost() const { return on_row ? kPrice * kJacobian : kPrice; }
    NlpDimensions dimensions() const override { return {2, 1, 1, 1}; }
    void bounds(VecRef xl, VecRef xu, VecRef gl, VecRef gu) const override {
        xl << -kInf, on_row ? -kInf : 0.0;
        xu.setConstant(kInf);
        gl[0] = on_row ? 0.0 : -kInf;
        gu[0] = on_row ? kInf : 1e6;
    }
    double eval_f(ConstVecRef x) const override { return std::exp(x[0]) - x[0] + cost() * x[1]; }
    void eval_grad_f(ConstVecRef x, VecRef g) const override { g << std::exp(x[0]) - 1.0, cost(); }
    void eval_g(ConstVecRef x, VecRef g) const override { g[0] = kJacobian * x[1]; }
    void jacobian_structure(IndexVecRef r, IndexVecRef c) const override {
        r[0] = 0;
        c[0] = 1;
    }
    void eval_jacobian(ConstVecRef, VecRef v) const override { v[0] = kJacobian; }
    void hessian_structure(IndexVecRef r, IndexVecRef c) const override { r[0] = c[0] = 0; }
    void eval_hessian(ConstVecRef x, double sigma, ConstVecRef, VecRef v) const override {
        v[0] = sigma * std::exp(x[0]);
    }
};

TEST_P(RelativeOptimality, TheLimitIsTheSameOnAScaledSolve) {
    for (const bool on_row : {true, false}) {
        for (const auto &[rows, columns] :
             {std::pair{false, false}, {true, false}, {false, true}, {true, true}}) {
            SCOPED_TRACE(std::string(on_row ? "row" : "bound") + (rows ? ", rows scaled" : "") +
                         (columns ? ", columns scaled" : ""));
            SqpOptions o;
            o.common.verbosity = Verbosity::kSilent;
            o.trust_region_initial = 100.0;
            o.row_scaling = rows;
            o.column_scaling = columns ? SqpColumnScaling::kAlways : SqpColumnScaling::kOff;
            o.experimental.set<experimental::SqpRelativeOptimalityTest>(true);
            SqpSolver s(o);
            detail::SqpSolverAccess::impl(s).use_active_set_kernel(GetParam());
            Problem problem(std::make_shared<PricedRowOrBound>(on_row));
            const SqpResult r = s.solve(problem, Vec{{3.0, 0.0}});
            ASSERT_EQ(r.scaling.active, rows) << "premise";
            ASSERT_EQ(r.scaling.columns_active, columns) << "premise";
            ASSERT_EQ(r.status, SolveStatus::kOptimal) << r.message;
            // The slopes on the way are 0.3, 0.02, 1e-4 and 4e-9; the limit is 1e-3.
            EXPECT_GT(r.stationarity, 1e-5);
            EXPECT_LE(r.stationarity, 1e-3);
            EXPECT_NEAR(std::abs(on_row ? r.lambda(0) : r.z(1)), 1e3, 1e-3);
            EXPECT_TRUE(says(r, "relative to the largest multiplier, 1e+03")) << r.message;
        }
    }
}

// u starts within feasibility_tol of its bound: its price times that distance is 5e-5 at a price
// of 100, inside the limit of 1e-4, and 5e-4 at a price of 1000, inside 1e3 times the tolerance
// but not inside the ceiling.
TEST_P(RelativeOptimality, AProductAboveTheCeilingIsNotOptimal) {
    for (const double price : {100.0, 1000.0}) {
        SCOPED_TRACE(price);
        const Descent d = run(1.0, price, true, GetParam(), Vec{{0.0, 5e-7}});
        ASSERT_EQ(d.r.status, SolveStatus::kOptimal) << d.r.message;
        EXPECT_EQ(d.r.x(1), price == 100.0 ? 5e-7 : 0.0);
        EXPECT_NEAR(d.r.convergence.complementarity, price == 100.0 ? 5e-5 : 0.0, 1e-12);
    }
}

/// min 1/2 |x|^2 + c'x + price u  s.t.  J (x_0 + x_k) <= 0 for k = 1..rows, u >= 0. At x = 0 the
/// price -share / J on every row balances c, and zero prices leave |c_0| = rows * share.
struct CutPrices final : Nlp {
    static constexpr double kJacobian = 1e3;
    int rows;
    double share, price;
    CutPrices(int k, double s, double p) : rows(k), share(s), price(p) {}
    int n() const { return rows + 2; }
    double linear(int i) const { return i == 0 ? rows * share : i <= rows ? share : price; }
    double curvature(int i) const { return i <= rows ? 1.0 : 0.0; }
    NlpDimensions dimensions() const override { return {n(), rows, 2 * rows, n()}; }
    void bounds(VecRef xl, VecRef xu, VecRef gl, VecRef gu) const override {
        xl.setConstant(-kInf);
        xl[rows + 1] = 0.0;
        xu.setConstant(kInf);
        gl.setConstant(-kInf);
        gu.setZero();
    }
    double eval_f(ConstVecRef x) const override {
        double f = 0.0;
        for (int i = 0; i < n(); ++i) {
            f += (0.5 * curvature(i) * x[i] + linear(i)) * x[i];
        }
        return f;
    }
    void eval_grad_f(ConstVecRef x, VecRef g) const override {
        for (int i = 0; i < n(); ++i) {
            g[i] = curvature(i) * x[i] + linear(i);
        }
    }
    void eval_g(ConstVecRef x, VecRef g) const override {
        for (int k = 0; k < rows; ++k) {
            g[k] = kJacobian * (x[0] + x[k + 1]);
        }
    }
    void jacobian_structure(IndexVecRef r, IndexVecRef c) const override {
        for (int k = 0; k < rows; ++k) {
            r[2 * k] = r[2 * k + 1] = k;
            c[2 * k] = 0;
            c[2 * k + 1] = k + 1;
        }
    }
    void eval_jacobian(ConstVecRef, VecRef v) const override { v.setConstant(kJacobian); }
    void hessian_structure(IndexVecRef r, IndexVecRef c) const override {
        for (int i = 0; i < n(); ++i) {
            r[i] = c[i] = i;
        }
    }
    void eval_hessian(ConstVecRef, double sigma, ConstVecRef, VecRef v) const override {
        for (int i = 0; i < n(); ++i) {
            v[i] = sigma * curvature(i);
        }
    }
};

/// The solve started at 0 with the price -share / J on every row, which the warm start keeps.
SqpResult solve_cut(int rows, double share, double price, bool relative, bool kernel) {
    const auto model = std::make_shared<CutPrices>(rows, share, price);
    SqpOptions o;
    o.common.verbosity = Verbosity::kSilent;
    Problem problem(model);
    const Vec origin = Vec::Zero(model->n());
    SqpWarmStart warm = SqpSolver(o).solve(problem, origin).sqp_warm_start;
    detail::SqpWarmState &state = detail::SqpWarmAccess::mutable_state(warm);
    state.x = origin;
    state.lambda_i = Vec::Constant(rows, -share / CutPrices::kJacobian);
    o.experimental.set<experimental::SqpRelativeOptimalityTest>(relative);
    SqpSolver s(o);
    detail::SqpSolverAccess::impl(s).use_active_set_kernel(kernel);
    return s.solve(problem, origin, warm);
}

// With a largest multiplier of 100 the relative limit is 1e-4.
TEST_P(RelativeOptimality, ANegativeMultiplierIsCutAndTheEndIsJudgedByTheSameTest) {
    const SqpResult relative = solve_cut(1, 5e-5, 100.0, true, GetParam());
    ASSERT_EQ(relative.status, SolveStatus::kOptimal) << relative.message;
    EXPECT_GT(relative.counters.diagnostics.ssn.ssn_sign_swept, 0) << "premise: a price was cut";
    EXPECT_GE(relative.lambda.minCoeff(), 0.0);
    EXPECT_NEAR(relative.stationarity, 5e-5, 1e-9);
    const SqpResult absolute = solve_cut(1, 5e-5, 100.0, false, GetParam());
    EXPECT_TRUE(absolute.status != SolveStatus::kOptimal || absolute.stationarity <= kTol)
        << absolute.message;
}

TEST_P(RelativeOptimality, WhereTheCutFailsTheTestThePointIsNotOptimal) {
    // Each of the three prices is inside the limit, their sum of 2.4e-4 is not.
    const SqpResult r = solve_cut(3, 8e-5, 100.0, true, GetParam());
    ASSERT_GT(r.counters.diagnostics.ssn.ssn_sign_swept, 0) << "premise: prices were cut";
    ASSERT_GT(r.stationarity, 1e-4) << "premise";
    EXPECT_NE(r.status, SolveStatus::kOptimal) << r.message;
}

/// 5e-3 x + 1000 u with u >= 0 and curvature 1e15 in x: the QP step in x is below the last bit
/// of x = 1, so the same QP comes up again with the slope 5e-3 and the bound price 1000 of u.
struct FlatSlope final : Nlp {
    NlpDimensions dimensions() const override { return {2, 0, 0, 2}; }
    void bounds(VecRef xl, VecRef xu, VecRef, VecRef) const override {
        xl << -kInf, 0.0;
        xu.setConstant(kInf);
    }
    double eval_f(ConstVecRef x) const override { return 5e-3 * x[0] + 1000.0 * x[1]; }
    void eval_grad_f(ConstVecRef, VecRef g) const override { g << 5e-3, 1000.0; }
    void eval_g(ConstVecRef, VecRef) const override {}
    void jacobian_structure(IndexVecRef, IndexVecRef) const override {}
    void eval_jacobian(ConstVecRef, VecRef) const override {}
    void hessian_structure(IndexVecRef r, IndexVecRef c) const override {
        r[0] = c[0] = 0;
        r[1] = c[1] = 1;
    }
    void eval_hessian(ConstVecRef, double, ConstVecRef, VecRef v) const override { v << 1e15, 1.0; }
};

TEST_P(RelativeOptimality, AFailingStationarityNamesTheRelativeLimit) {
    const auto model = std::make_shared<FlatSlope>();
    SqpOptions o;
    o.common.verbosity = Verbosity::kSilent;
    o.experimental.set<experimental::SqpRelativeOptimalityTest>(true);
    SqpSolver s(o);
    detail::SqpSolverAccess::impl(s).use_active_set_kernel(GetParam());
    Problem problem(model);
    const SqpResult r = s.solve(problem, Vec{{1.0, 0.0}});
    ASSERT_EQ(r.status, SolveStatus::kStalled) << r.message;
    EXPECT_EQ(r.counters.diagnostics.experimental.get("sqp.repeated_qp_ends"), 1);
    EXPECT_TRUE(says(r, "the stationarity of variable 0 is 0.005 (limit 0.001 by the relative "
                        "test, optimality_tol 1e-06)"))
        << r.message;
    EXPECT_FALSE(says(r, "(optimality_tol 0.001)")) << r.message;
}

/// min 1.11114 u + 100 v with u, v >= 0 and the row u <= 9e-7: at u = 9e-7, v = 0 the bound
/// price of u is 1.11114 and its product with the distance 9e-7 is 1.00003e-6.
struct BoundProductAfterCut final : Nlp {
    NlpDimensions dimensions() const override { return {2, 1, 1, 2}; }
    void bounds(VecRef xl, VecRef xu, VecRef gl, VecRef gu) const override {
        xl.setZero();
        xu.setConstant(kInf);
        gl[0] = -kInf;
        gu[0] = 9e-7;
    }
    double eval_f(ConstVecRef x) const override { return 1.11114 * x[0] + 100.0 * x[1]; }
    void eval_grad_f(ConstVecRef, VecRef g) const override { g << 1.11114, 100.0; }
    void eval_g(ConstVecRef x, VecRef g) const override { g[0] = x[0]; }
    void jacobian_structure(IndexVecRef r, IndexVecRef c) const override {
        r[0] = 0;
        c[0] = 0;
    }
    void eval_jacobian(ConstVecRef, VecRef v) const override { v[0] = 1.0; }
    void hessian_structure(IndexVecRef r, IndexVecRef c) const override {
        r[0] = c[0] = 0;
        r[1] = c[1] = 1;
    }
    void eval_hessian(ConstVecRef, double, ConstVecRef, VecRef v) const override { v.setZero(); }
};

SqpResult solve_bound_product_after_cut(bool relative, bool kernel) {
    const auto model = std::make_shared<BoundProductAfterCut>();
    SqpOptions o;
    o.common.verbosity = Verbosity::kSilent;
    Problem problem(model);
    const Vec origin = Vec::Zero(2);
    const Vec start = (Vec(2) << 9e-7, 0.0).finished();
    SqpWarmStart warm = SqpSolver(o).solve(problem, origin).sqp_warm_start;
    detail::SqpWarmState &state = detail::SqpWarmAccess::mutable_state(warm);
    state.x = start;
    state.lambda_i = Vec::Constant(1, -5e-5);
    state.z = Vec::Zero(2);
    o.experimental.set<experimental::SqpRelativeOptimalityTest>(relative);
    SqpSolver s(o);
    detail::SqpSolverAccess::impl(s).use_active_set_kernel(kernel);
    return s.solve(problem, start, warm);
}

TEST_P(RelativeOptimality, APointAfterACutSaysItPassesOnlyRelatively) {
    const SqpResult r = solve_bound_product_after_cut(true, GetParam());
    ASSERT_EQ(r.status, SolveStatus::kOptimal) << r.message;
    ASSERT_GT(r.counters.diagnostics.ssn.ssn_sign_swept, 0) << "premise: a price was cut";
    EXPECT_NEAR(r.x(0), 9e-7, 1e-12);
    EXPECT_EQ(r.lambda(0), 0.0);
    EXPECT_LE(r.stationarity, kTol);
    EXPECT_LE(r.convergence.complementarity, kTol);
    EXPECT_GT(r.complementarity, kTol) << "premise: the returned product passed relatively";
    EXPECT_TRUE(says(r, "relative to the largest multiplier, 100")) << r.message;
    const SqpResult absolute = solve_bound_product_after_cut(false, GetParam());
    EXPECT_FALSE(says(absolute, "relative to the largest multiplier")) << absolute.message;
}

} // namespace
