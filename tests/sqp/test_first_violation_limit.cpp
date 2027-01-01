// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// sqp.first_violation_limit: the experimental key that sets the funnel's Eq. (9)
// floor, its default 100, its refusals (on the option and on the funnel
// constructor), that it reaches the driver's funnel cold and with a warm start,
// and that a start above the value still uses 1.25 times the start's violation.

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>

#include <gtest/gtest.h>

#include <hven/core/start_level.h>
#include <hven/detail/solver/experimental_resolved.h>
#include <hven/detail/sqp/globalization/funnel.h>
#include <hven/detail/warmstart/sqp_warm_access.h>
#include <hven/experimental/options.h>
#include <hven/model/nlp.h>
#include <hven/model/problem.h>
#include <hven/sqp/sqp_solver.h>
#include <hven/warmstart/sqp_warm_start.h>

namespace {

using hven::experimental::SqpFirstViolationLimit;

// min x s.t. scale * (x^2 - 1) = 0 from x0 = 0.01, with the radius pinned large
// enough that the first trial's violation (scale * 2499.5) is far above any
// first limit tested here. The trial is rejected for its ceiling, so the first
// width survives to the exported warm state. scale = 100 puts 1.25 h0 above
// the default 100 floor.
struct OvershootModel final : hven::Nlp {
    explicit OvershootModel(double scale) : scale_(scale) {}

    hven::NlpDimensions dimensions() const override { return {1, 1, 1, 1}; }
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
        out << scale_ * (x[0] * x[0] - 1.0);
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_jacobian(hven::ConstVecRef x, hven::VecRef out) const override {
        out << scale_ * 2.0 * x[0];
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0;
        c << 0;
    }
    void eval_hessian(hven::ConstVecRef, double, hven::ConstVecRef lambda,
                      hven::VecRef out) const override {
        out << scale_ * 2.0 * lambda[0];
    }

  private:
    double scale_ = 1.0;
};

hven::SqpOptions base_options() {
    hven::SqpOptions o;
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.max_iterations = 1;
    o.trust_region_initial = 100.0;
    o.trust_region_max = 100.0;
    o.advanced.warm_full_step = false;
    return o;
}

struct SolveRun {
    hven::SqpResult result;
    double first_width = -1.0;
};

SolveRun solve_overshoot(hven::SqpOptions opts, double scale = 1.0,
                         const hven::SqpWarmStart *warm = nullptr) {
    SolveRun run;
    hven::Problem problem(std::make_shared<OvershootModel>(scale));
    hven::Vec x0(1);
    x0 << 0.01;
    hven::SqpSolver solver(opts);
    if (warm != nullptr)
        run.result = solver.solve(problem, x0, *warm);
    else
        run.result = solver.solve(problem, x0);
    run.first_width = hven::detail::SqpWarmAccess::state(run.result.sqp_warm_start).funnel_width;
    return run;
}

TEST(SqpFirstViolationLimit, TheConstantAndTheRegistrysDefaultAgree) {
    const hven::SqpOptions opts;
    EXPECT_DOUBLE_EQ(hven::detail::kFunnelTauBar, 100.0);
    EXPECT_DOUBLE_EQ(opts.experimental.get<SqpFirstViolationLimit>(), hven::detail::kFunnelTauBar);
    EXPECT_DOUBLE_EQ(
        hven::detail::resolve_sqp_experimental(opts.experimental).first_violation_limit,
        hven::detail::kFunnelTauBar);
}

TEST(SqpFirstViolationLimit, UnsetUses100AndKappaBarTimesTheStartViolation) {
    const hven::SqpOptions opts;
    EXPECT_FALSE(opts.experimental.is_set<SqpFirstViolationLimit>());

    const SolveRun below = solve_overshoot(base_options());
    ASSERT_FALSE(below.result.history.empty());
    const double h0_below = below.result.history[0].sqp->violation_l1;
    ASSERT_LT(hven::detail::kFunnelKappaBar * h0_below, hven::detail::kFunnelTauBar);
    EXPECT_DOUBLE_EQ(below.first_width, hven::detail::kFunnelTauBar);
    EXPECT_DOUBLE_EQ(below.first_width, std::max(hven::detail::kFunnelTauBar,
                                                 hven::detail::kFunnelKappaBar * h0_below));

    const SolveRun above = solve_overshoot(base_options(), 100.0);
    ASSERT_FALSE(above.result.history.empty());
    const double h0_above = above.result.history[0].sqp->violation_l1;
    ASSERT_GT(hven::detail::kFunnelKappaBar * h0_above, hven::detail::kFunnelTauBar);
    EXPECT_DOUBLE_EQ(above.first_width, hven::detail::kFunnelKappaBar * h0_above);
    EXPECT_DOUBLE_EQ(above.first_width, std::max(hven::detail::kFunnelTauBar,
                                                 hven::detail::kFunnelKappaBar * h0_above));
}

TEST(SqpFirstViolationLimit, TheOptionSetToTenReachesTheDriversFunnelCold) {
    hven::SqpOptions opts = base_options();
    opts.experimental.set<SqpFirstViolationLimit>(10.0);
    const SolveRun run = solve_overshoot(opts);
    ASSERT_FALSE(run.result.history.empty());
    const double h0 = run.result.history[0].sqp->violation_l1;
    ASSERT_LT(hven::detail::kFunnelKappaBar * h0, 10.0);
    EXPECT_DOUBLE_EQ(run.first_width, 10.0);
}

TEST(SqpFirstViolationLimit, TheOptionSetToTenReachesTheDriversFunnelWithAWarmStart) {
    hven::SqpOptions opts = base_options();
    opts.experimental.set<SqpFirstViolationLimit>(10.0);
    const SolveRun seed = solve_overshoot(opts);
    ASSERT_FALSE(seed.result.history.empty());
    ASSERT_DOUBLE_EQ(seed.first_width, 10.0);

    const SolveRun warm = solve_overshoot(opts, 1.0, &seed.result.sqp_warm_start);
    ASSERT_FALSE(warm.result.history.empty());
    EXPECT_GE(static_cast<int>(warm.result.counters.start_level_used),
              static_cast<int>(hven::StartLevel::kWarm));
    const double h0 = warm.result.history[0].sqp->violation_l1;
    ASSERT_LT(hven::detail::kFunnelKappaBar * h0, 10.0);
    EXPECT_DOUBLE_EQ(warm.first_width, 10.0);
}

TEST(SqpFirstViolationLimit, AStartAboveTheValueStillUsesKappaBarTimesItsViolation) {
    hven::SqpOptions opts = base_options();
    constexpr double kLimit = 0.1;
    opts.experimental.set<SqpFirstViolationLimit>(kLimit);
    const SolveRun run = solve_overshoot(opts);
    ASSERT_FALSE(run.result.history.empty());
    const double h0 = run.result.history[0].sqp->violation_l1;
    ASSERT_GT(h0, kLimit / 1.25) << "the fixture's start must be above the option";
    EXPECT_DOUBLE_EQ(run.first_width, hven::detail::kFunnelKappaBar * h0);
    EXPECT_GT(run.first_width, kLimit);
}

TEST(SqpFirstViolationLimit, TheFunnelConstructorRefusesNonPositiveAndNonFiniteValues) {
    for (const double bad : {0.0, -1.0, std::numeric_limits<double>::infinity(),
                             std::numeric_limits<double>::quiet_NaN()}) {
        try {
            hven::detail::FunnelStrategy strategy(bad);
            ADD_FAILURE() << "constructed a funnel with tau_bar = " << bad;
            (void)strategy;
        } catch (const std::invalid_argument &e) {
            const std::string what = e.what();
            EXPECT_NE(what.find("tau_bar"), std::string::npos) << what;
            EXPECT_NE(what.find("finite"), std::string::npos) << what;
        }
    }
}

TEST(SqpFirstViolationLimit, TheOptionRefusesNonPositiveAndNonFiniteValues) {
    for (const double bad : {0.0, -1.0, std::numeric_limits<double>::infinity(),
                             std::numeric_limits<double>::quiet_NaN()}) {
        hven::SqpOptions opts;
        try {
            opts.experimental.set<SqpFirstViolationLimit>(bad);
            ADD_FAILURE() << "accepted " << bad;
        } catch (const std::invalid_argument &e) {
            EXPECT_NE(std::string(e.what()).find("sqp.first_violation_limit"), std::string::npos)
                << e.what();
        }
        EXPECT_TRUE(opts.experimental.empty());
    }
}

} // namespace
