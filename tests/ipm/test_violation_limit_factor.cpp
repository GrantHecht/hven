// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#include <array>
#include <bit>
#include <cstdint>
#include <limits>
#include <memory>
#include <stdexcept>
#include <vector>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/detail/ipm/globalization/switching_acceptance.h>
#include <hven/detail/ipm/ipm_experimental_resolved.h>
#include <hven/experimental/options.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>
#include <hven/model/problem.h>

namespace {

using hven::detail::kThetaMaxFact;
using hven::experimental::IpmViolationLimitFactor;

// min ((x - target)^2 + y^2) / 2, subject to y = x^2, starting at (0, 0).
// The first Newton step is (target, 0), so the default filter can accept violation 9.
// With a limit of 1 the quarter step has violation 9/16 and still decreases the objective.
struct ParabolicEquality final : hven::Nlp {
    // If a backend needs fixture calibration, tune this target and keep the two trial
    // violations on opposite sides of 1.
    static constexpr double kTarget = 3.0;

    hven::NlpDimensions dimensions() const override { return {2, 1, 2, 2}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl.setConstant(-inf);
        xu.setConstant(inf);
        gl.setZero();
        gu.setZero();
    }
    double eval_f(hven::ConstVecRef x) const override {
        return 0.5 * ((x[0] - kTarget) * (x[0] - kTarget) + x[1] * x[1]);
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef out) const override {
        out << x[0] - kTarget, x[1];
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef out) const override { out << x[1] - x[0] * x[0]; }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0;
        c << 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef out) const override {
        out << -2.0 * x[0], 1.0;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef lambda,
                      hven::VecRef out) const override {
        out << obj_factor - 2.0 * lambda[0], obj_factor;
    }
};

struct ViolationLimitRun {
    hven::IpmResult result;
    // Two primals and one equality multiplier, with exact floating-point comparison.
    std::vector<std::array<std::uint64_t, 3>> iterate_bits;
};

ViolationLimitRun solve_parabolic_equality(hven::IpmOptions opts) {
    opts.common.verbosity = hven::Verbosity::kSilent;
    opts.common.threads = 1;
    opts.common.max_iterations = 2;
    opts.advanced.restoration_mode = hven::IpmRestorationMode::kOff;
    opts.advanced.max_second_order_corrections = 0;
    opts.advanced.watchdog = false;
    ViolationLimitRun run;
    hven::IpmSolver solver(opts);
    solver.set_iteration_callback(
        [&](const hven::IterationEvent &e) {
            run.iterate_bits.push_back({std::bit_cast<std::uint64_t>(e.x[0]),
                                        std::bit_cast<std::uint64_t>(e.x[1]),
                                        std::bit_cast<std::uint64_t>(e.lambda[0])});
            return hven::CallbackAction::kContinue;
        },
        hven::IterationPayload::kVectors);
    hven::Problem problem(std::make_shared<ParabolicEquality>());
    run.result = solver.solve(problem, Eigen::Vector2d::Zero());
    return run;
}

TEST(IpmViolationLimitFactor, RegistryAndEngineDefaultsMatchTheOriginalFactor) {
    const hven::IpmOptions opts;
    EXPECT_EQ(opts.experimental.get<IpmViolationLimitFactor>(), kThetaMaxFact);
    EXPECT_EQ(hven::detail::resolve_ipm_experimental(opts).violation_limit_factor, kThetaMaxFact);
}

TEST(IpmViolationLimitFactor, InvalidValuesAreRefusedAtSet) {
    hven::IpmOptions opts;
    for (const double value : {0.99, std::numeric_limits<double>::infinity(),
                               std::numeric_limits<double>::quiet_NaN()}) {
        EXPECT_THROW(opts.experimental.set<IpmViolationLimitFactor>(value), std::invalid_argument);
    }
    EXPECT_TRUE(opts.experimental.empty());
    EXPECT_NO_THROW(opts.experimental.set(IpmViolationLimitFactor::name, "1"));
}

TEST(IpmViolationLimitFactor, ClassicMeritRefusesAnExplicitFactor) {
    auto opts = hven::ipm_preset("classic");
    EXPECT_NO_THROW(hven::validate(opts));
    for (const double factor : {1.0, kThetaMaxFact}) {
        opts.experimental.set<IpmViolationLimitFactor>(factor);
        EXPECT_THROW(hven::validate(opts), std::invalid_argument);
    }
}

TEST(IpmViolationLimitFactor, FunnelAndModernMeritIgnoreTheFactor) {
    for (const auto mode : {hven::IpmAcceptanceMode::kFunnel, hven::IpmAcceptanceMode::kMerit}) {
        hven::IpmOptions opts;
        opts.advanced.acceptance_mode = mode;
        const auto unset = solve_parabolic_equality(opts);
        opts.experimental.set<IpmViolationLimitFactor>(1.0);
        const auto set = solve_parabolic_equality(opts);
        ASSERT_GE(unset.iterate_bits.size(), 2u);
        EXPECT_EQ(unset.iterate_bits, set.iterate_bits);
        EXPECT_EQ(unset.result.status, set.result.status);
    }
}

TEST(IpmViolationLimitFactor, ExplicitDefaultProducesIdenticalFilterIterates) {
    hven::IpmOptions opts;
    const auto unset = solve_parabolic_equality(opts);
    opts.experimental.set<IpmViolationLimitFactor>(1.0e4);
    const auto explicit_default = solve_parabolic_equality(opts);
    ASSERT_GE(unset.iterate_bits.size(), 2u);
    EXPECT_EQ(unset.iterate_bits, explicit_default.iterate_bits);
    EXPECT_EQ(unset.result.status, explicit_default.result.status);
}

TEST(IpmViolationLimitFactor, SmallerFactorBoundsAcceptedFilterIterates) {
    hven::IpmOptions opts;
    const auto default_run = solve_parabolic_equality(opts);
    opts.experimental.set<IpmViolationLimitFactor>(1.0);
    const auto limited = solve_parabolic_equality(opts);
    // A single unscaled equality makes the reported feasibility the filter's L1 violation.
    constexpr double limit = 1.0;
    const auto &default_history = default_run.result.history;
    ASSERT_GE(default_history.size(), 2u) << default_run.result.message;
    EXPECT_EQ(default_history[0].feasibility, 0.0);
    ASSERT_TRUE(default_history[1].accepted.value_or(false));
    EXPECT_GT(default_history[1].feasibility, limit);

    const auto &limited_history = limited.result.history;
    ASSERT_GE(limited_history.size(), 2u) << limited.result.message;
    EXPECT_EQ(limited_history[0].feasibility, 0.0);
    ASSERT_TRUE(limited_history[1].accepted.value_or(false));
    EXPECT_GT(limited_history[1].feasibility, 0.0);
    for (const auto &row : limited_history)
        if (row.accepted.value_or(false))
            EXPECT_LE(row.feasibility, limit) << "iteration " << row.iteration;
}

} // namespace
