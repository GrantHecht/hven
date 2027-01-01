// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// sqp.estimate_initial_multipliers: the cold-start least-squares estimate of the
// multipliers, its default off, its scope (cold, exact Hessians, no supplied
// multipliers), its refusal above IPOPT's constr_mult_init_max, its inequality sign
// and near-activity rule, and its inertness without constraints.

#include <cmath>
#include <limits>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <hven/core/start_level.h>
#include <hven/detail/qp/working_set.h>
#include <hven/detail/solver/experimental_resolved.h>
#include <hven/detail/solver/result_access.h>
#include <hven/detail/warmstart/sqp_warm_access.h>
#include <hven/experimental/options.h>
#include <hven/model/nlp.h>
#include <hven/model/problem.h>
#include <hven/sqp/sqp_solver.h>

namespace {

using hven::Index;
using hven::NlpDimensions;
using hven::Vec;

struct CircleEqualityModel final : hven::Nlp {
    NlpDimensions dimensions() const override { return {2, 1, 2, 2}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl << -inf, -inf;
        xu << inf, inf;
        gl << 0.0;
        gu << 0.0;
    }
    double eval_f(hven::ConstVecRef x) const override { return 0.5 * x[0] * x[0] + x[1]; }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef out) const override { out << x[0], 1.0; }
    void eval_g(hven::ConstVecRef x, hven::VecRef out) const override {
        out << x[0] * x[0] + x[1] * x[1] - 1.0;
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0;
        c << 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef out) const override {
        out << 2.0 * x[0], 2.0 * x[1];
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef lambda,
                      hven::VecRef out) const override {
        out << 1.0 + 2.0 * lambda[0], 2.0 * lambda[0];
    }
};

// min x s.t. 1e-4 (x - 1) = 0: the least-squares equality multiplier is -1e4,
// far above IPOPT's constr_mult_init_max.
struct TinyGradientEqualityModel final : hven::Nlp {
    NlpDimensions dimensions() const override { return {1, 1, 1, 1}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl << -inf;
        xu << inf;
        gl << 0.0;
        gu << 0.0;
    }
    double eval_f(hven::ConstVecRef x) const override { return x[0]; }
    void eval_grad_f(hven::ConstVecRef, hven::VecRef out) const override { out << 1.0; }
    void eval_g(hven::ConstVecRef x, hven::VecRef out) const override {
        out << 1e-4 * (x[0] - 1.0);
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef out) const override { out << 1e-4; }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef,
                      hven::VecRef out) const override {
        out << 0.0;
    }
};

// min -x0 - 2 x1 s.t. x0 + x1 <= 1, x0 <= 1/2, x0 - x1 <= 10. At (1/2, 1/2) the first two
// inequalities are active: their raw least-squares prices are (2, -1), so the negative second one
// is dropped and the first is refitted alone to 3/2.
struct InequalityRowsModel final : hven::Nlp {
    NlpDimensions dimensions() const override { return {2, 3, 5, 2}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl << -inf, -inf;
        xu << inf, inf;
        gl << -inf, -inf, -inf;
        gu << 0.0, 0.0, 0.0;
    }
    double eval_f(hven::ConstVecRef x) const override { return -x[0] - 2.0 * x[1]; }
    void eval_grad_f(hven::ConstVecRef, hven::VecRef out) const override { out << -1.0, -2.0; }
    void eval_g(hven::ConstVecRef x, hven::VecRef out) const override {
        out << x[0] + x[1] - 1.0, x[0] - 0.5, x[0] - x[1] - 10.0;
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0, 1, 2, 2;
        c << 0, 1, 0, 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef out) const override {
        out << 1.0, 1.0, 1.0, 1.0, -1.0;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef,
                      hven::VecRef out) const override {
        out << 0.0, 0.0;
    }
};

// min x1 s.t. x1 - 10 x0 = 0, x0 >= 0. At (0, 0) the fit over the free variable x1 gives the
// exact multiplier -1, and the stationarity drops from 1 to 0.
struct ActiveBoundEqualityModel final : hven::Nlp {
    NlpDimensions dimensions() const override { return {2, 1, 2, 2}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl << 0.0, -inf;
        xu << inf, inf;
        gl << 0.0;
        gu << 0.0;
    }
    double eval_f(hven::ConstVecRef x) const override { return x[1]; }
    void eval_grad_f(hven::ConstVecRef, hven::VecRef out) const override { out << 0.0, 1.0; }
    void eval_g(hven::ConstVecRef x, hven::VecRef out) const override { out << x[1] - 10.0 * x[0]; }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0;
        c << 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef out) const override { out << -10.0, 1.0; }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef,
                      hven::VecRef out) const override {
        out << 0.0, 0.0;
    }
};

// min 1e-3 x s.t. 1e-2 (x - 1) = 0. The multiplier is -0.1 in the caller's units; row scaling
// makes the engine's objective gradient 100 and its multiplier -1e4.
struct ScaledSmallGradientModel final : hven::Nlp {
    NlpDimensions dimensions() const override { return {1, 1, 1, 1}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl << -inf;
        xu << inf;
        gl << 0.0;
        gu << 0.0;
    }
    double eval_f(hven::ConstVecRef x) const override { return 1e-3 * x[0]; }
    void eval_grad_f(hven::ConstVecRef, hven::VecRef out) const override { out << 1e-3; }
    void eval_g(hven::ConstVecRef x, hven::VecRef out) const override {
        out << 1e-2 * (x[0] - 1.0);
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef out) const override { out << 1e-2; }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef,
                      hven::VecRef out) const override {
        out << 0.0;
    }
};

// min 1/2 x^2 s.t. x = 1 given twice.
struct DependentEqualityModel final : hven::Nlp {
    NlpDimensions dimensions() const override { return {1, 2, 2, 1}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl << -inf;
        xu << inf;
        gl << 0.0, 0.0;
        gu << 0.0, 0.0;
    }
    double eval_f(hven::ConstVecRef x) const override { return 0.5 * x[0] * x[0]; }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef out) const override { out << x[0]; }
    void eval_g(hven::ConstVecRef x, hven::VecRef out) const override {
        out << x[0] - 1.0, x[0] - 1.0;
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 0;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef out) const override { out << 1.0, 1.0; }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef,
                      hven::VecRef out) const override {
        out << 1.0;
    }
};

// min x1 + x2 s.t. x0 + x1 + x2 = 2, x0 fixed at 1, x1 >= 0. At (1, 0, 1) both x0 and x1 are
// at bounds and left out; the free x2 gives the exact multiplier -1.
struct FixedAndBoundAtStartModel final : hven::Nlp {
    NlpDimensions dimensions() const override { return {3, 1, 3, 3}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl << 1.0, 0.0, -inf;
        xu << 1.0, inf, inf;
        gl << 0.0;
        gu << 0.0;
    }
    double eval_f(hven::ConstVecRef x) const override { return x[1] + x[2]; }
    void eval_grad_f(hven::ConstVecRef, hven::VecRef out) const override { out << 0.0, 1.0, 1.0; }
    void eval_g(hven::ConstVecRef x, hven::VecRef out) const override {
        out << x[0] + x[1] + x[2] - 2.0;
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0, 0;
        c << 0, 1, 2;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef out) const override { out << 1.0, 1.0, 1.0; }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1, 2;
        c << 0, 1, 2;
    }
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef,
                      hven::VecRef out) const override {
        out << 0.0, 0.0, 0.0;
    }
};

// min 1000 x0 + b x1 s.t. 256 x0 + 512 x1 + 2^20 x2 = 0, x2 fixed at 0.
struct ScaledSingleRowModel final : hven::Nlp {
    explicit ScaledSingleRowModel(double b) : b_(b) {}
    NlpDimensions dimensions() const override { return {3, 1, 3, 3}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl << -inf, -inf, 0.0;
        xu << inf, inf, 0.0;
        gl << 0.0;
        gu << 0.0;
    }
    double eval_f(hven::ConstVecRef x) const override { return 1000.0 * x[0] + b_ * x[1]; }
    void eval_grad_f(hven::ConstVecRef, hven::VecRef out) const override { out << 1000.0, b_, 0.0; }
    void eval_g(hven::ConstVecRef x, hven::VecRef out) const override {
        out << 256.0 * x[0] + 512.0 * x[1] + 1048576.0 * x[2];
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0, 0;
        c << 0, 1, 2;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef out) const override {
        out << 256.0, 512.0, 1048576.0;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1, 2;
        c << 0, 1, 2;
    }
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef,
                      hven::VecRef out) const override {
        out << 0.0, 0.0, 0.0;
    }

  private:
    double b_;
};

// min 1/2 ((x0-1)^2 + x1^2), no constraints.
struct UnconstrainedModel final : hven::Nlp {
    NlpDimensions dimensions() const override { return {2, 0, 0, 2}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef, hven::VecRef) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl << -inf, -inf;
        xu << inf, inf;
    }
    double eval_f(hven::ConstVecRef x) const override {
        return 0.5 * ((x[0] - 1.0) * (x[0] - 1.0) + x[1] * x[1]);
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef out) const override {
        out << x[0] - 1.0, x[1];
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef,
                      hven::VecRef out) const override {
        out << 1.0, 1.0;
    }
};

hven::SqpOptions base_options() {
    hven::SqpOptions o;
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.max_iterations = 60;
    o.common.optimality_tol = 1e-8;
    o.common.feasibility_tol = 1e-8;
    return o;
}

void enable_estimate(hven::SqpOptions &o) {
    o.experimental.set<hven::experimental::SqpEstimateInitialMultipliers>(true);
}

struct ScaledEstimateRun {
    Vec lambda;
    hven::SqpResult result;
};

ScaledEstimateRun run_scaled_estimate(double b) {
    hven::Problem problem(std::make_shared<ScaledSingleRowModel>(b));
    Vec x0(3);
    x0 << 1.0, 0.0, 0.0;
    hven::SqpOptions opts = base_options();
    opts.common.max_iterations = 0;
    opts.row_scaling = true;
    opts.column_scaling = hven::SqpColumnScaling::kAlways;
    opts.advanced.equality_basis = false;
    enable_estimate(opts);
    hven::SqpSolver solver(opts);
    Vec first;
    bool seen = false;
    solver.set_iteration_callback([&](const hven::IterationEvent &e) {
        if (!seen) {
            first = e.lambda;
            seen = true;
        }
        return hven::CallbackAction::kContinue;
    });
    hven::SqpResult result = solver.solve(problem, x0);
    return {first, result};
}

hven::SqpResult solve_circle(const hven::SqpOptions &opts, const Vec &x0) {
    hven::Problem problem(std::make_shared<CircleEqualityModel>());
    hven::SqpSolver solver(opts);
    return solver.solve(problem, x0);
}

Vec circle_start() {
    Vec x0(2);
    x0 << 0.05, -std::sqrt(1.0 - 0.05 * 0.05);
    return x0;
}

void expect_same_histories(const hven::SqpResult &a, const hven::SqpResult &b) {
    ASSERT_EQ(a.history.size(), b.history.size());
    for (std::size_t k = 0; k < a.history.size(); ++k) {
        const auto &ha = a.history[k];
        const auto &hb = b.history[k];
        EXPECT_EQ(ha.f, hb.f) << "row " << k;
        EXPECT_EQ(ha.stationarity, hb.stationarity) << "row " << k;
        EXPECT_EQ(ha.stationarity_caller, hb.stationarity_caller) << "row " << k;
        EXPECT_EQ(ha.feasibility, hb.feasibility) << "row " << k;
        EXPECT_EQ(ha.feasibility_caller, hb.feasibility_caller) << "row " << k;
        EXPECT_EQ(ha.complementarity, hb.complementarity) << "row " << k;
        EXPECT_EQ(ha.complementarity_caller, hb.complementarity_caller) << "row " << k;
        EXPECT_EQ(ha.step_norm, hb.step_norm) << "row " << k;
        EXPECT_EQ(ha.accepted, hb.accepted) << "row " << k;
    }
}

void expect_bit_same_result(const hven::SqpResult &a, const hven::SqpResult &b) {
    EXPECT_EQ(a.status, b.status);
    EXPECT_EQ(a.iterations, b.iterations);
    EXPECT_EQ(a.f, b.f);
    EXPECT_EQ(a.x, b.x);
    EXPECT_EQ(hven::detail::engine_rows(a).lambda_e, hven::detail::engine_rows(b).lambda_e);
    EXPECT_EQ(hven::detail::engine_rows(a).lambda_i, hven::detail::engine_rows(b).lambda_i);
    EXPECT_EQ(a.z, b.z);
    std::ostringstream ca;
    std::ostringstream cb;
    hven::dump_counters(a, ca);
    hven::dump_counters(b, cb);
    EXPECT_EQ(ca.str(), cb.str());
    expect_same_histories(a, b);
}

TEST(InitialMultiplierEstimate, TheOptionLowersTheFirstStationarityAndReachesTheSameOptimum) {
    const Vec x0 = circle_start();
    hven::SqpOptions off = base_options();
    hven::SqpOptions on = base_options();
    enable_estimate(on);

    const hven::SqpResult without = solve_circle(off, x0);
    const hven::SqpResult with = solve_circle(on, x0);
    ASSERT_FALSE(without.history.empty());
    ASSERT_FALSE(with.history.empty());
    EXPECT_LT(with.history.front().stationarity_caller,
              0.25 * without.history.front().stationarity_caller);

    EXPECT_EQ(without.status, hven::SolveStatus::kOptimal);
    EXPECT_EQ(with.status, hven::SolveStatus::kOptimal);
    EXPECT_NEAR(with.f, without.f, 1e-8);
    EXPECT_NEAR(with.x[0], 0.0, 1e-7);
    EXPECT_NEAR(with.x[1], -1.0, 1e-7);
}

TEST(InitialMultiplierEstimate, UnsetIsBitForBitExplicitFalse) {
    const Vec x0 = circle_start();
    hven::SqpOptions unset = base_options();
    hven::SqpOptions off = base_options();
    off.experimental.set<hven::experimental::SqpEstimateInitialMultipliers>(false);

    const hven::SqpResult a = solve_circle(unset, x0);
    const hven::SqpResult b = solve_circle(off, x0);
    expect_bit_same_result(a, b);
}

TEST(InitialMultiplierEstimate, SuppliedMultipliersAreNotReplaced) {
    hven::SqpOptions opts = base_options();
    opts.common.max_iterations = 0;
    enable_estimate(opts);

    Vec x0(2);
    x0 << 0.05, -std::sqrt(1.0 - 0.05 * 0.05);
    hven::detail::SqpWarmState warm;
    warm.valid = true;
    warm.x = x0;
    warm.lambda_e = Vec(1);
    warm.lambda_e << 0.25;
    warm.lambda_i = Vec(0);
    warm.z = Vec::Zero(2);
    warm.ineq_active.assign(0, 0);
    warm.bound_active.assign(2, 0);
    warm.qp_working_set = hven::detail::WorkingSet(2, 0);
    warm.structure_hash = 0;

    hven::Problem problem(std::make_shared<CircleEqualityModel>());
    hven::SqpSolver solver(opts);
    const hven::SqpResult result =
        solver.solve(problem, x0, hven::detail::SqpWarmAccess::wrap(warm));

    EXPECT_EQ(result.counters.start_level_used, hven::StartLevel::kSeeded);
    ASSERT_EQ(hven::detail::engine_rows(result).lambda_e.size(), 1);
    EXPECT_DOUBLE_EQ(hven::detail::engine_rows(result).lambda_e[0], 0.25);
}

TEST(InitialMultiplierEstimate, QuasiNewtonModeIsUnchanged) {
    const Vec x0 = circle_start();
    hven::SqpOptions off = base_options();
    off.hessian_mode = hven::SqpHessianMode::kLbfgsDamped;
    hven::SqpOptions on = off;
    enable_estimate(on);

    const hven::SqpResult a = solve_circle(off, x0);
    const hven::SqpResult b = solve_circle(on, x0);
    EXPECT_EQ(a.status, b.status);
    EXPECT_EQ(a.iterations, b.iterations);
    EXPECT_EQ(a.f, b.f);
    EXPECT_EQ(a.x, b.x);
    EXPECT_EQ(a.counters.factorizations, b.counters.factorizations);
    expect_same_histories(a, b);
}

TEST(InitialMultiplierEstimate, AnEstimateAboveTheCapIsRefused) {
    hven::Problem problem(std::make_shared<TinyGradientEqualityModel>());
    Vec x0(1);
    x0 << 0.5;
    hven::SqpOptions off = base_options();
    hven::SqpOptions on = base_options();
    enable_estimate(on);

    hven::SqpSolver solver_off(off);
    hven::SqpSolver solver_on(on);
    const hven::SqpResult a = solver_off.solve(problem, x0);
    const hven::SqpResult b = solver_on.solve(problem, x0);
    EXPECT_EQ(a.status, b.status);
    EXPECT_EQ(a.iterations, b.iterations);
    EXPECT_EQ(a.f, b.f);
    EXPECT_EQ(a.x, b.x);
    EXPECT_EQ(hven::detail::engine_rows(a).lambda_e, hven::detail::engine_rows(b).lambda_e);
    EXPECT_EQ(hven::detail::engine_rows(a).lambda_i, hven::detail::engine_rows(b).lambda_i);
    expect_same_histories(a, b);
}

TEST(InitialMultiplierEstimate, InactiveInequalityGetsZeroAndNegativeActivePriceIsDropped) {
    hven::SqpOptions opts = base_options();
    opts.common.max_iterations = 0;
    enable_estimate(opts);

    Vec x0(2);
    x0 << 0.5, 0.5;
    hven::Problem problem(std::make_shared<InequalityRowsModel>());
    hven::SqpSolver solver(opts);
    std::vector<Vec> seen;
    solver.set_iteration_callback([&](const hven::IterationEvent &e) {
        if (seen.empty()) {
            seen.emplace_back(e.lambda);
        }
        return hven::CallbackAction::kContinue;
    });
    const hven::SqpResult result = solver.solve(problem, x0);

    ASSERT_EQ(seen.size(), 1U);
    ASSERT_EQ(seen[0].size(), 3);
    // Read before the end of the solve sweeps negative prices to zero.
    EXPECT_NEAR(seen[0][0], 1.5, 1e-9);
    EXPECT_EQ(seen[0][1], 0.0);
    EXPECT_EQ(seen[0][2], 0.0);
    for (Index j = 0; j < seen[0].size(); ++j) {
        EXPECT_GE(seen[0][j], 0.0);
    }
    ASSERT_EQ(hven::detail::engine_rows(result).lambda_i.size(), 3);
    EXPECT_GT(hven::detail::engine_rows(result).lambda_i[0], 0.0);
    EXPECT_EQ(hven::detail::engine_rows(result).lambda_i[1], 0.0);
    EXPECT_EQ(hven::detail::engine_rows(result).lambda_i[2], 0.0);
}

TEST(InitialMultiplierEstimate, ActiveBoundVariableIsLeftOutAndTheExactEstimateIsKept) {
    // min x1 s.t. x1 - 10 x0 = 0, x0 >= 0, from (0, 0). The free x1 gives
    // 1 + lambda = 0, so lambda = -1. The variable x0 sits at its bound and is left out of the
    // fit even though the bound's multiplier is 10, so the estimate is kept: the stationarity
    // drops from 1 to 0 and the start, feasible and complementary, passes at once and the solve
    // ends at iteration 0.
    hven::SqpOptions off = base_options();
    hven::SqpOptions on = base_options();
    enable_estimate(on);
    Vec x0(2);
    x0 << 0.0, 0.0;
    hven::Problem problem(std::make_shared<ActiveBoundEqualityModel>());

    hven::SqpSolver solver_off(off);
    hven::SqpSolver solver_on(on);
    const hven::SqpResult without = solver_off.solve(problem, x0);
    const hven::SqpResult with = solver_on.solve(problem, x0);
    EXPECT_EQ(with.status, hven::SolveStatus::kOptimal);
    EXPECT_EQ(with.iterations, 0);
    EXPECT_LT(with.iterations, without.iterations);
    ASSERT_EQ(hven::detail::engine_rows(with).lambda_e.size(), 1);
    EXPECT_NEAR(hven::detail::engine_rows(with).lambda_e[0], -1.0, 1e-9);
    EXPECT_NEAR(with.x[0], 0.0, 1e-9);
    EXPECT_NEAR(with.x[1], 0.0, 1e-9);
}

TEST(InitialMultiplierEstimate, ScaledAndUnscaledKeepTheSameEstimate) {
    // min 1e-3 x s.t. 1e-2 (x - 1) = 0: lambda = -0.1 in the caller's units. With row
    // scaling the objective factor is 1e5 and the engine multiplier -1e4; the cap must read
    // the caller's 0.1, not the engine's 1e4.
    hven::Problem problem(std::make_shared<ScaledSmallGradientModel>());
    Vec x0(1);
    x0 << 0.0;
    for (const bool scaled : {false, true}) {
        SCOPED_TRACE(scaled);
        hven::SqpOptions opts = base_options();
        opts.row_scaling = scaled;
        enable_estimate(opts);
        hven::SqpSolver solver(opts);
        std::vector<Vec> seen;
        solver.set_iteration_callback([&](const hven::IterationEvent &e) {
            if (seen.empty()) {
                seen.emplace_back(e.lambda);
            }
            return hven::CallbackAction::kContinue;
        });
        const hven::SqpResult result = solver.solve(problem, x0);
        ASSERT_EQ(seen.size(), 1U);
        ASSERT_EQ(seen[0].size(), 1);
        EXPECT_NEAR(seen[0][0], -0.1, 1e-9);
        EXPECT_EQ(result.status, hven::SolveStatus::kOptimal);
        EXPECT_NEAR(result.x[0], 1.0, 1e-7);
        ASSERT_EQ(hven::detail::engine_rows(result).lambda_e.size(), 1);
        EXPECT_NEAR(hven::detail::engine_rows(result).lambda_e[0], -0.1, 1e-7);
        EXPECT_EQ(result.scaling.active, scaled);
    }
}

TEST(InitialMultiplierEstimate, DependentEqualitiesEndOptimalWithFiniteMultipliers) {
    // The two identical rows give M = [1 1] and b = -2; with the 1e-4 dual regularization delta
    // the fit (M'M + delta^2 I) lambda = M'b shares -2/(2 + 1e-8) = -1 + 5e-9 evenly between them,
    // shifted from -1 by delta^2/2 = 5e-9.
    hven::Problem problem(std::make_shared<DependentEqualityModel>());
    Vec x0(1);
    x0 << 2.0;
    hven::SqpOptions opts = base_options();
    enable_estimate(opts);
    hven::SqpSolver solver(opts);
    std::vector<Vec> seen;
    solver.set_iteration_callback([&](const hven::IterationEvent &e) {
        if (seen.empty()) {
            seen.emplace_back(e.lambda);
        }
        return hven::CallbackAction::kContinue;
    });
    const hven::SqpResult result = solver.solve(problem, x0);
    EXPECT_EQ(result.status, hven::SolveStatus::kOptimal);
    EXPECT_NEAR(result.x[0], 1.0, 1e-7);
    ASSERT_EQ(seen.size(), 1U);
    ASSERT_EQ(seen[0].size(), 2);
    const double regularized = -2.0 / (2.0 + 1e-8);
    EXPECT_NEAR(seen[0][0], regularized, 1e-7);
    EXPECT_NEAR(seen[0][1], regularized, 1e-7);
    ASSERT_EQ(hven::detail::engine_rows(result).lambda_e.size(), 2);
    EXPECT_TRUE(hven::detail::engine_rows(result).lambda_e.allFinite());
}

TEST(InitialMultiplierEstimate, FixedAndActiveBoundVariablesAreLeftOut) {
    // min x1 + x2 s.t. x0 + x1 + x2 = 2, x0 fixed at 1, x1 >= 0, from (1, 0, 1). Only the
    // free x2 enters the fit: 1 + lambda = 0, so lambda = -1 and the start is already optimal.
    hven::Problem problem(std::make_shared<FixedAndBoundAtStartModel>());
    Vec x0(3);
    x0 << 1.0, 0.0, 1.0;
    hven::SqpOptions opts = base_options();
    enable_estimate(opts);
    hven::SqpSolver solver(opts);
    const hven::SqpResult result = solver.solve(problem, x0);
    EXPECT_EQ(result.status, hven::SolveStatus::kOptimal);
    EXPECT_EQ(result.iterations, 0);
    ASSERT_EQ(hven::detail::engine_rows(result).lambda_e.size(), 1);
    EXPECT_NEAR(hven::detail::engine_rows(result).lambda_e[0], -1.0, 1e-9);
    EXPECT_NEAR(result.x[0], 1.0, 1e-9);
    EXPECT_NEAR(result.x[1], 0.0, 1e-9);
    EXPECT_NEAR(result.x[2], 1.0, 1e-9);
}

TEST(InitialMultiplierEstimate, ScaledRowAndColumnFactorsAreReadInTheRightDirection) {
    // Ruiz column scaling rounds J = [256, 512, 2^20] to d = (4, 2, 1/1024), row scaling
    // gives r = 100/1024 and s = 0.025. Only free x and y enter the fit, with weights
    // 1/min(1, s d) = (10, 20); in caller units lambda = -(1000 + 2b)/1280, which is
    // -0.1953125 at b = -375. The cap reads |lambda| 2^20/1000: 204.8 there, kept, and
    // 1638.4 at b = 500, refused, so lambda is exactly 0. Each single reversal changes a
    // run: the row factor in the multiplier conversion or the column factor in the fit
    // weights zeroes the first, while either factor in the Jacobian read or the column
    // factor in the objective-gradient gives -1.5625 in the second.
    const ScaledEstimateRun negative = run_scaled_estimate(-375.0);
    const ScaledEstimateRun positive = run_scaled_estimate(500.0);
    const ScaledEstimateRun *runs[] = {&negative, &positive};
    for (const ScaledEstimateRun *run : runs) {
        ASSERT_EQ(run->lambda.size(), 1);
        EXPECT_TRUE(run->result.scaling.active);
        EXPECT_TRUE(run->result.scaling.columns_active);
        EXPECT_DOUBLE_EQ(run->result.scaling.column_min, 1.0 / 1024.0);
        EXPECT_DOUBLE_EQ(run->result.scaling.column_max, 4.0);
        EXPECT_DOUBLE_EQ(run->result.scaling.row_min, 100.0 / 1024.0);
        EXPECT_DOUBLE_EQ(run->result.scaling.row_max, 100.0 / 1024.0);
    }
    EXPECT_NEAR(negative.lambda[0], -0.1953125, 1e-9);
    EXPECT_EQ(positive.lambda[0], 0.0);
}

TEST(InitialMultiplierEstimate, NoFactorizationLeftSkipsTheEstimate) {
    const Vec x0 = circle_start();
    hven::SqpOptions off = base_options();
    off.common.max_factorizations = 0;
    hven::SqpOptions on = off;
    enable_estimate(on);
    const hven::SqpResult a = solve_circle(off, x0);
    const hven::SqpResult b = solve_circle(on, x0);
    expect_bit_same_result(a, b);
}

TEST(InitialMultiplierEstimate, WithoutConstraintsNothingHappens) {
    hven::Problem problem(std::make_shared<UnconstrainedModel>());
    Vec x0(2);
    x0 << 0.25, 0.5;
    hven::SqpOptions off = base_options();
    hven::SqpOptions on = base_options();
    enable_estimate(on);

    hven::SqpSolver solver_off(off);
    hven::SqpSolver solver_on(on);
    hven::SqpResult a;
    hven::SqpResult b;
    ASSERT_NO_THROW(a = solver_off.solve(problem, x0));
    ASSERT_NO_THROW(b = solver_on.solve(problem, x0));
    EXPECT_EQ(a.status, hven::SolveStatus::kOptimal);
    EXPECT_EQ(b.status, a.status);
    EXPECT_EQ(a.f, b.f);
    EXPECT_EQ(a.x, b.x);
    EXPECT_EQ(a.counters.factorizations, b.counters.factorizations);
    expect_same_histories(a, b);
}

} // namespace
