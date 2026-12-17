// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

// v0.2.1: the free-mode start of the interior-point engine, two experimental keys.
//
//   - `ipm.unit_multiplier_start` (on by default since 0.2.1 where the monotone barrier
//     schedule runs, off when unset elsewhere): the inequality-slack and variable-bound
//     multipliers start at 1 (Waechter & Biegler 2006 Sec. 3.6) instead of barrier_initial /
//     distance (the v0.2.0 start), which makes every starting complementarity product equal --
//     the LOQO oracle then reads xi = 1 and returns sigma = 0. Multipliers the caller supplies (a
//     warm start) still replace the start values.
//   - `ipm.free_mu_sigma_min`: a lower bound on the LOQO oracle's centring parameter (Nocedal,
//     Waechter & Waltz 2009 Sec. 4; Ipopt's quality-function sigma_min).

#include <cmath>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include <Eigen/Core>
#include <gtest/gtest.h>

#include <hven/detail/ipm/classic_adaptive_governor.h>
#include <hven/detail/model/nlp_adapter.h>
#include <hven/detail/model/problem_access.h>
#include <hven/ipm/ipm_solver.h>
#include <hven/model/nlp.h>
#include <hven/warmstart/warm_start.h>

#include "model/support/hs_problems.h"
#include "support/ipm_v020_search.h"

namespace {

using hven::IpmOptions;
using hven::IpmResult;
using hven::SolveStatus;

// min (x0 - 2)^2 + (x1 - 3)^2  s.t.  x0 + x1 <= 10,  x0 - x1 <= 5,  0 <= x0 <= 4,  x1 >= -1.
// Two inequality rows with different starting slacks and three bound sides at different
// distances: a mu0/distance start gives every multiplier a different value, a constant start one.
struct TwoRowsBounded final : hven::Nlp {
    hven::NlpDimensions dimensions() const override { return {2, 2, 4, 2}; }
    void bounds(hven::VecRef xl, hven::VecRef xu, hven::VecRef gl, hven::VecRef gu) const override {
        const double inf = std::numeric_limits<double>::infinity();
        xl << 0.0, -1.0;
        xu << 4.0, inf;
        gl << -inf, -inf;
        gu << 10.0, 5.0;
    }
    double eval_f(hven::ConstVecRef x) const override {
        return (x[0] - 2.0) * (x[0] - 2.0) + (x[1] - 3.0) * (x[1] - 3.0);
    }
    void eval_grad_f(hven::ConstVecRef x, hven::VecRef g) const override {
        g << 2.0 * (x[0] - 2.0), 2.0 * (x[1] - 3.0);
    }
    void eval_g(hven::ConstVecRef x, hven::VecRef g) const override {
        g << x[0] + x[1], x[0] - x[1];
    }
    void jacobian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 0, 1, 1;
        c << 0, 1, 0, 1;
    }
    void eval_jacobian(hven::ConstVecRef, hven::VecRef v) const override {
        v << 1.0, 1.0, 1.0, -1.0;
    }
    void hessian_structure(hven::IndexVecRef r, hven::IndexVecRef c) const override {
        r << 0, 1;
        c << 0, 1;
    }
    void eval_hessian(hven::ConstVecRef, double obj_factor, hven::ConstVecRef,
                      hven::VecRef v) const override {
        v << 2.0 * obj_factor, 2.0 * obj_factor;
    }
    std::string name() const override { return "TwoRowsBounded"; }
};

const Eigen::Vector2d kStart(1.0, 0.5);

// The v0.2.0 search (the v0.2.0 start included): these keys act in the free barrier mode, which
// the 0.2.1 default (the monotone barrier) never enters.
IpmOptions base_options() {
    IpmOptions o = hven::test_support::ipm_v020_search();
    o.common.verbosity = hven::Verbosity::kSilent;
    o.common.threads = 1;
    o.phases = {hven::IpmPhase::kOptimize};
    return o;
}

// The first event of the solve (the start point, before any step) and the barrier parameter of
// the second (the first update's).
struct StartEvents {
    Eigen::VectorXd lambda, z_lower, z_upper;
    double mu1 = std::numeric_limits<double>::quiet_NaN();
    IpmResult result;
};

StartEvents run(const IpmOptions &o, const hven::WarmStart &warm = {}) {
    const auto program = hven::detail::make_nlp_program(std::make_shared<TwoRowsBounded>());
    hven::IpmSolver solver(o);
    StartEvents ev;
    int seen = 0;
    solver.set_iteration_callback(
        [&](const hven::IterationEvent &e) {
            if (seen == 0) {
                ev.lambda = e.lambda;
                ev.z_lower = e.z_lower;
                ev.z_upper = e.z_upper;
            } else if (seen == 1 && e.ipm) {
                ev.mu1 = e.ipm->mu;
            }
            ++seen;
            return hven::CallbackAction::kContinue;
        },
        hven::IterationPayload::kVectors | hven::IterationPayload::kBoundMultipliers);
    ev.result = solver.solve(hven::detail::problem_ref(*program), kStart, warm);
    return ev;
}

// The constant start: the two inequality rows' multipliers are one value, and so are the three
// bound sides' (reported multipliers are divided by the objective scale, a common factor).
TEST(UnitMultiplierStart, TheSlackAndBoundMultipliersStartEqual) {
    IpmOptions on = base_options();
    on.experimental.set("ipm.unit_multiplier_start", "true");
    const StartEvents a = run(on);
    ASSERT_EQ(a.lambda.size(), 2);
    ASSERT_EQ(a.z_lower.size(), 2);
    EXPECT_GT(std::abs(a.lambda[0]), 0.0);
    EXPECT_EQ(std::abs(a.lambda[0]), std::abs(a.lambda[1]));
    EXPECT_EQ(a.z_lower[0], a.z_lower[1]);
    EXPECT_EQ(a.z_upper[0], a.z_lower[0]);
    EXPECT_EQ(std::abs(a.lambda[0]), a.z_lower[0]);
    EXPECT_EQ(a.result.status, SolveStatus::kOptimal);
    EXPECT_NEAR(a.result.x[0], 2.0, 1e-6);
    EXPECT_NEAR(a.result.x[1], 3.0, 1e-6);

    // Off (the v0.2.0 start): mu0 / distance, a different value per pair.
    const StartEvents b = run(base_options());
    EXPECT_NE(std::abs(b.lambda[0]), std::abs(b.lambda[1]));
    EXPECT_NE(b.z_lower[0], b.z_lower[1]);
}

// A warm start's multipliers replace the start values whatever the key says: the start event of
// a warm-started solve is the same with the key on and off.
TEST(UnitMultiplierStart, AWarmStartsMultipliersAreNotOverwritten) {
    const StartEvents cold = run(base_options());
    ASSERT_EQ(cold.result.status, SolveStatus::kOptimal);
    const hven::WarmStart &warm = cold.result.warm_start;
    IpmOptions on = base_options();
    on.experimental.set("ipm.unit_multiplier_start", "true");
    const StartEvents a = run(base_options(), warm);
    const StartEvents b = run(on, warm);
    ASSERT_EQ(a.lambda.size(), 2);
    EXPECT_EQ(a.lambda, b.lambda);
    EXPECT_EQ(a.z_lower, b.z_lower);
    EXPECT_EQ(a.z_upper, b.z_upper);
    EXPECT_NE(std::abs(b.lambda[0]), std::abs(b.lambda[1])) << "the warm values, not a constant";
}

// The LOQO oracle: sigma = min(0.8, 0.1 (0.05 (1 - xi) / xi)^3), xi = min / average. At xi = 1
// sigma is 0; the key bounds it below, and changes nothing where sigma already exceeds the bound.
TEST(FreeMuSigmaMin, TheLoqoOraclesCentringParameterIsBoundedBelow) {
    const hven::detail::ClassicAdaptiveGovernor gov;
    EXPECT_EQ(gov.loqo_mu(1e-3, 1e-3), 0.0);
    EXPECT_EQ(gov.loqo_mu(1e-3, 1e-3, 0.0), 0.0);
    EXPECT_DOUBLE_EQ(gov.loqo_mu(1e-3, 1e-3, 1e-6), 1e-9);
    // xi = 0.01: sigma = 0.1 * 4.95^3 = 12.1 -> capped at 0.8, above any bound in range.
    EXPECT_EQ(gov.loqo_mu(1.0, 0.01, 0.5), gov.loqo_mu(1.0, 0.01));
    EXPECT_DOUBLE_EQ(gov.loqo_mu(1.0, 0.01), 0.8);
}

// End to end: at the default start every product equals barrier_initial, the first free-mode
// update takes sigma = 0 and mu falls to barrier_min; with the key it is sigma_min times the
// average complementarity.
TEST(FreeMuSigmaMin, TheFirstUpdateNoLongerCollapsesMu) {
    const IpmOptions def = base_options();
    const StartEvents a = run(def);
    EXPECT_EQ(a.mu1, def.barrier_min);
    IpmOptions on = base_options();
    on.experimental.set("ipm.free_mu_sigma_min", "1e-2");
    const StartEvents b = run(on);
    EXPECT_GT(b.mu1, def.barrier_min);
    EXPECT_NEAR(b.mu1, 1e-2 * def.barrier_initial, 1e-12 * def.barrier_initial);
    EXPECT_EQ(b.result.status, SolveStatus::kOptimal);
}

TEST(FreeMuSigmaMin, OutOfRangeValuesAreRefused) {
    IpmOptions o = base_options();
    EXPECT_THROW(o.experimental.set("ipm.free_mu_sigma_min", "0.9"), std::invalid_argument);
    EXPECT_THROW(o.experimental.set("ipm.free_mu_sigma_min", "-1e-6"), std::invalid_argument);
}

// The default reads the unit start and no sigma_min: the two keys set to those values are the
// default solve, value for value; the v0.2.0 start and sigma_min = 1e-6 solve the HS cells too.
TEST(FreeModeStart, TheDefaultIsTheUnitStartAndEachSettingSolves) {
    for (const int hs : {1, 12, 38}) {
        SCOPED_TRACE(hs);
        const hven::test_support::HsProblem p = hven::test_support::make_hs(hs);
        IpmOptions def;
        def.common.verbosity = hven::Verbosity::kSilent;
        def.common.threads = 1;
        IpmOptions set = def;
        set.experimental.set("ipm.unit_multiplier_start", "true");
        set.experimental.set("ipm.free_mu_sigma_min", "0");
        IpmOptions v020_start = def;
        v020_start.experimental.set("ipm.unit_multiplier_start", "false");
        IpmOptions floor = def;
        floor.experimental.set("ipm.free_mu_sigma_min", "1e-6");
        hven::IpmSolver sa(def), sb(set), sc(v020_start), sd(floor);
        const IpmResult a = sa.solve(hven::detail::problem_ref(*p.model), p.model->start_point());
        const IpmResult b = sb.solve(hven::detail::problem_ref(*p.model), p.model->start_point());
        EXPECT_EQ(a.status, b.status);
        EXPECT_EQ(a.iterations, b.iterations);
        EXPECT_EQ(a.x, b.x);
        EXPECT_EQ(a.lambda, b.lambda);
        EXPECT_EQ(a.z, b.z);
        EXPECT_EQ(a.status, SolveStatus::kOptimal);
        for (hven::IpmSolver *s : {&sc, &sd}) {
            const IpmResult c =
                s->solve(hven::detail::problem_ref(*p.model), p.model->start_point());
            EXPECT_EQ(c.status, SolveStatus::kOptimal);
            EXPECT_NEAR(c.f, p.f_star, 1e-6 * std::max(1.0, std::abs(p.f_star)));
        }
    }
}

// The default search (the unit start on): a warm start's multipliers replace the start values,
// so the start event of a warm-started default solve equals the v0.2.0 start's.
TEST(UnitMultiplierStart, AWarmStartsMultipliersReplaceTheDefaultStart) {
    IpmOptions def;
    def.common.verbosity = hven::Verbosity::kSilent;
    def.common.threads = 1;
    const StartEvents cold = run(def);
    ASSERT_EQ(cold.result.status, SolveStatus::kOptimal);
    IpmOptions off = def;
    off.experimental.set("ipm.unit_multiplier_start", "false");
    const StartEvents a = run(def, cold.result.warm_start);
    const StartEvents b = run(off, cold.result.warm_start);
    ASSERT_EQ(a.lambda.size(), 2);
    EXPECT_EQ(a.lambda, b.lambda);
    EXPECT_EQ(a.z_lower, b.z_lower);
    EXPECT_EQ(a.z_upper, b.z_upper);
    EXPECT_NE(std::abs(a.lambda[0]), std::abs(a.lambda[1])) << "the warm values, not a constant";
    // Cold, the default starts every pair at the same value.
    EXPECT_EQ(std::abs(cold.lambda[0]), std::abs(cold.lambda[1]));
}

} // namespace
